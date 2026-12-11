// Vulkan renderer: one pipeline, meshes in one vertex and one index buffer, a depth buffer, a swapchain.
#pragma once
#include <vulkan/vulkan.h>
#include <vector>
#include <functional>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include "mesh.hpp"
#include "math3d.hpp"
#include "shaders_spv.hpp"

#ifdef __ANDROID__
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "Chess3DVk", __VA_ARGS__)
#else
#define LOGI(...) (printf(__VA_ARGS__), printf("\n"))
#endif

struct DrawItem { int mesh; float tr[4]; float tint[4]; };
struct PushData { float vp[16]; float tr[4]; float tint[4]; };   // 96 bytes

class Renderer {
public:
    uint32_t width = 0, height = 0;
    bool ready = false;

    // makeSurface creates the window surface once the instance exists (that part is Android-only).
    bool init(const std::function<VkSurfaceKHR(VkInstance)>& makeSurface, uint32_t w, uint32_t h, const std::vector<MeshData>& meshes) {
        width = w; height = h;
        if (!createInstance()) return false;
        surface = makeSurface(instance);
        if (surface == VK_NULL_HANDLE) { LOGI("no surface"); return false; }
        if (!pickDevice() || !createDevice()) return false;
        if (!createSwapchain()) return false;
        if (!createRenderPass() || !createDepthAndFramebuffers()) return false;
        if (!createPipeline()) return false;
        if (!createCommands()) return false;
        if (!uploadMeshes(meshes)) return false;
        ready = true;
        LOGI("Vulkan ready: %ux%u, %u swapchain images", extent.width, extent.height, (unsigned)images.size());
        return true;
    }

    void needResize() { resizeNeeded = true; }
    uint32_t extentW() const { return extent.width; }
    uint32_t extentH() const { return extent.height; }

    void term() {
        ready = false;
        if (device) {
            vkDeviceWaitIdle(device);
            destroySwapchainParts();
            for (int f = 0; f < FRAMES; f++) {
                if (semAcquire[f]) vkDestroySemaphore(device, semAcquire[f], nullptr);
                if (fence[f]) vkDestroyFence(device, fence[f], nullptr);
                semAcquire[f] = VK_NULL_HANDLE; fence[f] = VK_NULL_HANDLE;
            }
            if (pool) vkDestroyCommandPool(device, pool, nullptr);
            if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
            if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
            if (rp) vkDestroyRenderPass(device, rp, nullptr);
            freeBuffer(vb, vbMem); freeBuffer(ib, ibMem);
            vkDestroyDevice(device, nullptr);
        }
        if (surface && instance) vkDestroySurfaceKHR(instance, surface, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
        device = VK_NULL_HANDLE; instance = VK_NULL_HANDLE; surface = VK_NULL_HANDLE;
        pool = VK_NULL_HANDLE; pipeline = VK_NULL_HANDLE; layout = VK_NULL_HANDLE; rp = VK_NULL_HANDLE;
    }

    void draw(const M4& viewProj, const std::vector<DrawItem>& items, const float clear[3]) {
        if (!ready) return;
        if (resizeNeeded) { resizeNeeded = false; if (!recreateSwapchain()) return; }
        vkWaitForFences(device, 1, &fence[frame], VK_TRUE, UINT64_MAX);
        uint32_t idx = 0;
        VkResult r = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, semAcquire[frame], VK_NULL_HANDLE, &idx);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) { recreateSwapchain(); return; }
        if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { LOGI("acquire failed %d", (int)r); return; }
        vkResetFences(device, 1, &fence[frame]);

        VkCommandBuffer cb = cmd[frame];
        vkResetCommandBuffer(cb, 0);
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cb, &bi);
        VkClearValue cv[2] = {};
        cv[0].color = {{clear[0], clear[1], clear[2], 1.f}};
        cv[1].depthStencil = {1.f, 0};
        VkRenderPassBeginInfo rb = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rb.renderPass = rp; rb.framebuffer = framebuffers[idx];
        rb.renderArea.extent = extent; rb.clearValueCount = 2; rb.pClearValues = cv;
        vkCmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        VkViewport vp = {0, 0, (float)extent.width, (float)extent.height, 0.f, 1.f};
        VkRect2D sc = {{0, 0}, extent};
        vkCmdSetViewport(cb, 0, 1, &vp); vkCmdSetScissor(cb, 0, 1, &sc);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cb, 0, 1, &vb, &off);
        vkCmdBindIndexBuffer(cb, ib, 0, VK_INDEX_TYPE_UINT32);
        for (const DrawItem& d : items) {
            if (d.mesh < 0 || d.mesh >= (int)ranges.size()) continue;
            PushData pc;
            std::memcpy(pc.vp, viewProj.m, 64); std::memcpy(pc.tr, d.tr, 16); std::memcpy(pc.tint, d.tint, 16);
            vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushData), &pc);
            vkCmdDrawIndexed(cb, ranges[d.mesh].count, 1, ranges[d.mesh].first, 0, 0);
        }
        vkCmdEndRenderPass(cb);
        vkEndCommandBuffer(cb);

        VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = 1; si.pWaitSemaphores = &semAcquire[frame]; si.pWaitDstStageMask = &wait;
        si.commandBufferCount = 1; si.pCommandBuffers = &cb;
        si.signalSemaphoreCount = 1; si.pSignalSemaphores = &semRender[idx];
        if (vkQueueSubmit(queue, 1, &si, fence[frame]) != VK_SUCCESS) { LOGI("submit failed"); return; }
        VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &semRender[idx];
        pi.swapchainCount = 1; pi.pSwapchains = &swapchain; pi.pImageIndices = &idx;
        r = vkQueuePresentKHR(queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) resizeNeeded = true;
        frame = (frame + 1) % FRAMES;
    }

private:
    static const int FRAMES = 2;
    struct Range { uint32_t first, count; };
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t qfam = 0;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_B8G8R8A8_UNORM, depthFormat = VK_FORMAT_D32_SFLOAT;
    VkExtent2D extent = {0, 0};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    std::vector<VkSemaphore> semRender;
    VkImage depthImg = VK_NULL_HANDLE; VkDeviceMemory depthMem = VK_NULL_HANDLE; VkImageView depthView = VK_NULL_HANDLE;
    VkRenderPass rp = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd[FRAMES] = {};
    VkSemaphore semAcquire[FRAMES] = {};
    VkFence fence[FRAMES] = {};
    int frame = 0;
    bool resizeNeeded = false;
    VkBuffer vb = VK_NULL_HANDLE, ib = VK_NULL_HANDLE;
    VkDeviceMemory vbMem = VK_NULL_HANDLE, ibMem = VK_NULL_HANDLE;
    std::vector<Range> ranges;

    uint32_t memType(uint32_t bits, VkMemoryPropertyFlags want) {
        VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(phys, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
        return 0xFFFFFFFFu;
    }
    bool makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buf, VkDeviceMemory& mem) {
        VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size; bi.usage = usage; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(device, &bi, nullptr, &buf) != VK_SUCCESS) return false;
        VkMemoryRequirements mr; vkGetBufferMemoryRequirements(device, buf, &mr);
        uint32_t t = memType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (t == 0xFFFFFFFFu) return false;
        VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size; ai.memoryTypeIndex = t;
        if (vkAllocateMemory(device, &ai, nullptr, &mem) != VK_SUCCESS) return false;
        return vkBindBufferMemory(device, buf, mem, 0) == VK_SUCCESS;
    }
    void freeBuffer(VkBuffer& b, VkDeviceMemory& m) {
        if (b) vkDestroyBuffer(device, b, nullptr);
        if (m) vkFreeMemory(device, m, nullptr);
        b = VK_NULL_HANDLE; m = VK_NULL_HANDLE;
    }

    bool createInstance() {
        VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
        ai.pApplicationName = "Real Chess 3D"; ai.apiVersion = VK_API_VERSION_1_0;
        const char* exts[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
        VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &ai; ci.enabledExtensionCount = 2; ci.ppEnabledExtensionNames = exts;
        VkResult r = vkCreateInstance(&ci, nullptr, &instance);
        if (r != VK_SUCCESS) { LOGI("vkCreateInstance failed %d", (int)r); return false; }
        return true;
    }
    bool pickDevice() {
        uint32_t n = 0; vkEnumeratePhysicalDevices(instance, &n, nullptr);
        std::vector<VkPhysicalDevice> devs(n); vkEnumeratePhysicalDevices(instance, &n, devs.data());
        for (VkPhysicalDevice d : devs) {
            uint32_t qn = 0; vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
            std::vector<VkQueueFamilyProperties> qs(qn); vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
            for (uint32_t i = 0; i < qn; i++) {
                VkBool32 present = VK_FALSE; vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface, &present);
                if ((qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                    phys = d; qfam = i;
                    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(d, &p);
                    LOGI("GPU: %s (Vulkan %u.%u)", p.deviceName, VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion));
                    return true;
                }
            }
        }
        LOGI("no suitable GPU"); return false;
    }
    bool createDevice() {
        float prio = 1.f;
        VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = qfam; qi.queueCount = 1; qi.pQueuePriorities = &prio;
        const char* exts[] = {"VK_KHR_swapchain"};
        VkDeviceCreateInfo ci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        ci.queueCreateInfoCount = 1; ci.pQueueCreateInfos = &qi; ci.enabledExtensionCount = 1; ci.ppEnabledExtensionNames = exts;
        if (vkCreateDevice(phys, &ci, nullptr, &device) != VK_SUCCESS) { LOGI("vkCreateDevice failed"); return false; }
        vkGetDeviceQueue(device, qfam, 0, &queue);
        return true;
    }
    bool createSwapchain(VkSwapchainKHR old = VK_NULL_HANDLE) {
        VkSurfaceCapabilitiesKHR caps; vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps);
        extent = caps.currentExtent;
        if (extent.width == 0xFFFFFFFFu) extent = {width, height};
        if (extent.width == 0 || extent.height == 0) return false;
        uint32_t fn = 0; vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, nullptr);
        std::vector<VkSurfaceFormatKHR> fm(fn); vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, fm.data());
        VkSurfaceFormatKHR chosen = fm[0];
        for (auto& f : fm) if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) { chosen = f; break; }
        format = chosen.format;
        uint32_t count = caps.minImageCount + 1;
        if (caps.maxImageCount > 0 && count > caps.maxImageCount) count = caps.maxImageCount;
        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if (!(caps.supportedCompositeAlpha & alpha)) alpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        VkSwapchainCreateInfoKHR ci = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        ci.surface = surface; ci.minImageCount = count; ci.imageFormat = format; ci.imageColorSpace = chosen.colorSpace;
        ci.imageExtent = extent; ci.imageArrayLayers = 1; ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ci.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;   // Android turns the picture if the phone is turned
        ci.compositeAlpha = alpha; ci.presentMode = VK_PRESENT_MODE_FIFO_KHR; ci.clipped = VK_TRUE; ci.oldSwapchain = old;
        if (vkCreateSwapchainKHR(device, &ci, nullptr, &swapchain) != VK_SUCCESS) { LOGI("swapchain failed"); return false; }
        uint32_t n = 0; vkGetSwapchainImagesKHR(device, swapchain, &n, nullptr);
        images.resize(n); vkGetSwapchainImagesKHR(device, swapchain, &n, images.data());
        views.resize(n);
        for (uint32_t i = 0; i < n; i++) {
            VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = images[i]; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = format;
            vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            if (vkCreateImageView(device, &vi, nullptr, &views[i]) != VK_SUCCESS) return false;
        }
        semRender.resize(n);
        for (uint32_t i = 0; i < n; i++) {
            VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            vkCreateSemaphore(device, &si, nullptr, &semRender[i]);
        }
        return true;
    }
    bool createRenderPass() {
        const VkFormat cands[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D16_UNORM};
        for (VkFormat f : cands) {
            VkFormatProperties p; vkGetPhysicalDeviceFormatProperties(phys, f, &p);
            if (p.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) { depthFormat = f; break; }
        }
        VkAttachmentDescription at[2] = {};
        at[0].format = format; at[0].samples = VK_SAMPLE_COUNT_1_BIT;
        at[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; at[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        at[1].format = depthFormat; at[1].samples = VK_SAMPLE_COUNT_1_BIT;
        at[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; at[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference cr = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, dr = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp = {};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 1; sp.pColorAttachments = &cr; sp.pDepthStencilAttachment = &dr;
        VkSubpassDependency dep = {};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL; dep.dstSubpass = 0;
        VkPipelineStageFlags st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep.srcStageMask = st; dep.dstStageMask = st;
        dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo ci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        ci.attachmentCount = 2; ci.pAttachments = at; ci.subpassCount = 1; ci.pSubpasses = &sp; ci.dependencyCount = 1; ci.pDependencies = &dep;
        return vkCreateRenderPass(device, &ci, nullptr, &rp) == VK_SUCCESS;
    }
    bool createDepthAndFramebuffers() {
        VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D; ii.format = depthFormat; ii.extent = {extent.width, extent.height, 1};
        ii.mipLevels = 1; ii.arrayLayers = 1; ii.samples = VK_SAMPLE_COUNT_1_BIT; ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT; ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &ii, nullptr, &depthImg) != VK_SUCCESS) return false;
        VkMemoryRequirements mr; vkGetImageMemoryRequirements(device, depthImg, &mr);
        uint32_t t = memType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (t == 0xFFFFFFFFu) return false;
        VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.allocationSize = mr.size; ai.memoryTypeIndex = t;
        if (vkAllocateMemory(device, &ai, nullptr, &depthMem) != VK_SUCCESS) return false;
        vkBindImageMemory(device, depthImg, depthMem, 0);
        VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = depthImg; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = depthFormat;
        vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vi, nullptr, &depthView) != VK_SUCCESS) return false;
        framebuffers.resize(views.size());
        for (size_t i = 0; i < views.size(); i++) {
            VkImageView att[2] = {views[i], depthView};
            VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fi.renderPass = rp; fi.attachmentCount = 2; fi.pAttachments = att; fi.width = extent.width; fi.height = extent.height; fi.layers = 1;
            if (vkCreateFramebuffer(device, &fi, nullptr, &framebuffers[i]) != VK_SUCCESS) return false;
        }
        return true;
    }
    VkShaderModule shaderModule(const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = bytes; ci.pCode = code;
        VkShaderModule m = VK_NULL_HANDLE; vkCreateShaderModule(device, &ci, nullptr, &m); return m;
    }
    bool createPipeline() {
        VkShaderModule vs = shaderModule(vert_spv, sizeof(vert_spv)), fs = shaderModule(frag_spv, sizeof(frag_spv));
        if (!vs || !fs) return false;
        VkPipelineShaderStageCreateInfo stg[2] = {};
        stg[0].sType = stg[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stg[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stg[0].module = vs; stg[0].pName = "main";
        stg[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stg[1].module = fs; stg[1].pName = "main";
        VkVertexInputBindingDescription bd = {0, sizeof(Vtx), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription ad[3] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}, {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 24}};
        VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bd; vi.vertexAttributeDescriptionCount = 3; vi.pVertexAttributeDescriptions = ad;
        VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1; vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.f;
        VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE; ds.depthWriteEnable = VK_TRUE; ds.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState cba = {};
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1; cb.pAttachments = &cba;
        VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;
        VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushData)};
        VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount = 1; li.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(device, &li, nullptr, &layout) != VK_SUCCESS) return false;
        VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gi.stageCount = 2; gi.pStages = stg; gi.pVertexInputState = &vi; gi.pInputAssemblyState = &ia; gi.pViewportState = &vp;
        gi.pRasterizationState = &rs; gi.pMultisampleState = &ms; gi.pDepthStencilState = &ds; gi.pColorBlendState = &cb; gi.pDynamicState = &dy;
        gi.layout = layout; gi.renderPass = rp; gi.subpass = 0;
        VkResult r = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gi, nullptr, &pipeline);
        vkDestroyShaderModule(device, vs, nullptr); vkDestroyShaderModule(device, fs, nullptr);
        if (r != VK_SUCCESS) { LOGI("pipeline failed %d", (int)r); return false; }
        return true;
    }
    bool createCommands() {
        VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pi.queueFamilyIndex = qfam;
        if (vkCreateCommandPool(device, &pi, nullptr, &pool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = FRAMES;
        if (vkAllocateCommandBuffers(device, &ai, cmd) != VK_SUCCESS) return false;
        for (int f = 0; f < FRAMES; f++) {
            VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (vkCreateSemaphore(device, &si, nullptr, &semAcquire[f]) != VK_SUCCESS || vkCreateFence(device, &fi, nullptr, &fence[f]) != VK_SUCCESS) return false;
        }
        return true;
    }
    bool uploadMeshes(const std::vector<MeshData>& meshes) {
        std::vector<Vtx> vs; std::vector<uint32_t> is;
        for (const MeshData& m : meshes) {
            uint32_t vOff = (uint32_t)vs.size();
            ranges.push_back({(uint32_t)is.size(), (uint32_t)m.i.size()});
            vs.insert(vs.end(), m.v.begin(), m.v.end());
            for (uint32_t i : m.i) is.push_back(i + vOff);
        }
        if (!makeBuffer(vs.size() * sizeof(Vtx), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vb, vbMem)) return false;
        if (!makeBuffer(is.size() * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, ib, ibMem)) return false;
        void* p = nullptr;
        vkMapMemory(device, vbMem, 0, VK_WHOLE_SIZE, 0, &p); std::memcpy(p, vs.data(), vs.size() * sizeof(Vtx)); vkUnmapMemory(device, vbMem);
        vkMapMemory(device, ibMem, 0, VK_WHOLE_SIZE, 0, &p); std::memcpy(p, is.data(), is.size() * 4); vkUnmapMemory(device, ibMem);
        LOGI("meshes: %u vertices, %u indices", (unsigned)vs.size(), (unsigned)is.size());
        return true;
    }
    void destroySwapchainParts() {
        for (auto f : framebuffers) vkDestroyFramebuffer(device, f, nullptr);
        framebuffers.clear();
        if (depthView) vkDestroyImageView(device, depthView, nullptr);
        if (depthImg) vkDestroyImage(device, depthImg, nullptr);
        if (depthMem) vkFreeMemory(device, depthMem, nullptr);
        depthView = VK_NULL_HANDLE; depthImg = VK_NULL_HANDLE; depthMem = VK_NULL_HANDLE;
        for (auto v : views) vkDestroyImageView(device, v, nullptr);
        views.clear();
        for (auto s : semRender) vkDestroySemaphore(device, s, nullptr);
        semRender.clear();
        if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
    }
    bool recreateSwapchain() {
        vkDeviceWaitIdle(device);
        destroySwapchainParts();
        if (!createSwapchain() || !createDepthAndFramebuffers()) { LOGI("could not rebuild the swapchain"); return false; }
        return true;
    }
};
