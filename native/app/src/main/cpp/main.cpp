// Android entry point: window, touch and the main loop. Everything else is in app.hpp and renderer.hpp.
#include <android_native_app_glue.h>
#include <android/native_window.h>
#include <android/native_activity.h>
#include <android/window.h>
#include <android/input.h>
#include <android/looper.h>
#include <time.h>
#include "app.hpp"

struct Engine { android_app* app; App* game; Renderer* rend; bool focus = false; };

static double nowSec() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }

static int32_t onInput(android_app* a, AInputEvent* e) {
    Engine* en = (Engine*)a->userData;
    if (AInputEvent_getType(e) != AINPUT_EVENT_TYPE_MOTION) return 0;
    int32_t act = AMotionEvent_getAction(e);
    int code = act & AMOTION_EVENT_ACTION_MASK;
    int n = (int)AMotionEvent_getPointerCount(e);
    int lifted = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    float x0 = AMotionEvent_getX(e, 0), y0 = AMotionEvent_getY(e, 0);
    float x1 = n > 1 ? AMotionEvent_getX(e, 1) : 0.f, y1 = n > 1 ? AMotionEvent_getY(e, 1) : 0.f;
    switch (code) {
    case AMOTION_EVENT_ACTION_DOWN: en->game->onTouch(0, n, x0, y0, x1, y1); break;
    case AMOTION_EVENT_ACTION_UP: en->game->onTouch(1, n, x0, y0, x1, y1); break;
    case AMOTION_EVENT_ACTION_MOVE: en->game->onTouch(2, n, x0, y0, x1, y1); break;
    case AMOTION_EVENT_ACTION_POINTER_DOWN: en->game->onTouch(3, n, x0, y0, x1, y1); break;
    case AMOTION_EVENT_ACTION_POINTER_UP: {   // Pass the finger that stays down as the second position
        int keep = lifted == 0 ? 1 : 0;
        en->game->onTouch(4, n, x0, y0, AMotionEvent_getX(e, keep), AMotionEvent_getY(e, keep));
        break;
    }
    case AMOTION_EVENT_ACTION_CANCEL: en->game->onTouch(5, n, x0, y0, x1, y1); break;
    default: break;
    }
    return 1;
}

static void onCmd(android_app* a, int32_t cmd) {
    Engine* en = (Engine*)a->userData;
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        if (a->window) {
            ANativeWindow* win = a->window;
            auto makeSurface = [win](VkInstance inst) -> VkSurfaceKHR {
                VkAndroidSurfaceCreateInfoKHR ci = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
                ci.window = win;
                VkSurfaceKHR s = VK_NULL_HANDLE;
                if (vkCreateAndroidSurfaceKHR(inst, &ci, nullptr, &s) != VK_SUCCESS) return VK_NULL_HANDLE;
                return s;
            };
            if (!en->rend->init(makeSurface, (uint32_t)ANativeWindow_getWidth(win), (uint32_t)ANativeWindow_getHeight(win), App::buildMeshes())) {
                LOGI("Vulkan could not start");
                en->rend->term();
            }
        }
        break;
    case APP_CMD_TERM_WINDOW: en->rend->term(); break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONFIG_CHANGED: en->rend->needResize(); break;
    case APP_CMD_GAINED_FOCUS: en->focus = true; break;
    case APP_CMD_LOST_FOCUS: en->focus = false; break;
    default: break;
    }
}

void android_main(android_app* app) {
    static App game;
    Renderer rend;
    Engine en{app, &game, &rend};
    app->userData = &en;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
    std::vector<DrawItem> items;
    const float clear[3] = {0.05f, 0.06f, 0.07f};
    while (true) {
        int events; android_poll_source* src;
        while (ALooper_pollOnce((rend.ready && en.focus) ? 0 : -1, nullptr, &events, (void**)&src) >= 0) {
            if (src) src->process(app, src);
            if (app->destroyRequested) { rend.term(); return; }
        }
        if (rend.ready && en.focus) {
            game.resize((float)rend.extentW(), (float)rend.extentH());
            game.update(nowSec());
            M4 vp; game.build(items, vp);
            rend.draw(vp, items, clear);
        }
    }
}
