package com.realchess3d.app;

import android.Manifest;
import android.os.Build;

import androidx.annotation.NonNull;

import com.getcapacitor.JSObject;
import com.getcapacitor.PermissionState;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;
import com.getcapacitor.annotation.Permission;
import com.getcapacitor.annotation.PermissionCallback;
import com.google.android.gms.nearby.Nearby;
import com.google.android.gms.nearby.connection.AdvertisingOptions;
import com.google.android.gms.nearby.connection.ConnectionInfo;
import com.google.android.gms.nearby.connection.ConnectionLifecycleCallback;
import com.google.android.gms.nearby.connection.ConnectionResolution;
import com.google.android.gms.nearby.connection.ConnectionsClient;
import com.google.android.gms.nearby.connection.DiscoveredEndpointInfo;
import com.google.android.gms.nearby.connection.DiscoveryOptions;
import com.google.android.gms.nearby.connection.EndpointDiscoveryCallback;
import com.google.android.gms.nearby.connection.Payload;
import com.google.android.gms.nearby.connection.PayloadCallback;
import com.google.android.gms.nearby.connection.PayloadTransferUpdate;
import com.google.android.gms.nearby.connection.Strategy;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Local multiplayer for Real Chess 3D using Google's Nearby Connections API.
 * Two phones find each other over Bluetooth / Wi-Fi with no internet and no server.
 *
 * JS side (see www/index.html):  ensurePermissions, startHosting, startDiscovery, stopDiscovery,
 * connectTo, send, stopAll   and the events  found, lost, connected, data, disconnected, failed.
 */
@CapacitorPlugin(
    name = "Nearby",
    permissions = {
        @Permission(alias = "location", strings = { Manifest.permission.ACCESS_FINE_LOCATION }),
        @Permission(alias = "bluetooth", strings = {
            Manifest.permission.BLUETOOTH_SCAN,
            Manifest.permission.BLUETOOTH_ADVERTISE,
            Manifest.permission.BLUETOOTH_CONNECT
        }),
        @Permission(alias = "wifi", strings = { Manifest.permission.NEARBY_WIFI_DEVICES })
    }
)
public class NearbyPlugin extends Plugin {

    private static final String SERVICE_ID = "com.realchess3d.app.chess";
    private static final Strategy STRATEGY = Strategy.P2P_POINT_TO_POINT; // exactly two players

    private ConnectionsClient client;
    private String remoteId = null;      // the opponent, once connected
    private String myName = "Player";
    private boolean advertising = false;
    private boolean discovering = false;

    private ConnectionsClient client() {
        if (client == null) client = Nearby.getConnectionsClient(getContext());
        return client;
    }

    /* ---------------- permissions ---------------- */

    private String[] neededAliases() {
        List<String> a = new ArrayList<>();
        int sdk = Build.VERSION.SDK_INT;
        if (sdk <= 32) a.add("location");              // Android 12L and below need location for nearby scanning
        if (sdk >= 31) a.add("bluetooth");             // Android 12+
        if (sdk >= 33) a.add("wifi");                  // Android 13+
        return a.toArray(new String[0]);
    }

    private boolean allGranted() {
        for (String alias : neededAliases()) {
            if (getPermissionState(alias) != PermissionState.GRANTED) return false;
        }
        return true;
    }

    @PluginMethod
    public void ensurePermissions(PluginCall call) {
        if (allGranted()) {
            JSObject r = new JSObject();
            r.put("granted", true);
            call.resolve(r);
            return;
        }
        requestPermissionForAliases(neededAliases(), call, "permissionsResult");
    }

    @PermissionCallback
    private void permissionsResult(PluginCall call) {
        JSObject r = new JSObject();
        r.put("granted", allGranted());
        call.resolve(r);
    }

    /* ---------------- hosting (advertising) ---------------- */

    @PluginMethod
    public void startHosting(final PluginCall call) {
        final String name = call.getString("name", "Room");
        myName = name;
        stopAllInternal();
        AdvertisingOptions options = new AdvertisingOptions.Builder().setStrategy(STRATEGY).build();
        client().startAdvertising(name, SERVICE_ID, lifecycle, options)
            .addOnSuccessListener(v -> { advertising = true; call.resolve(); })
            .addOnFailureListener(e -> call.reject("Could not open the room: " + e.getMessage()));
    }

    /* ---------------- joining (discovery) ---------------- */

    @PluginMethod
    public void startDiscovery(final PluginCall call) {
        if (discovering) { client().stopDiscovery(); discovering = false; }
        DiscoveryOptions options = new DiscoveryOptions.Builder().setStrategy(STRATEGY).build();
        client().startDiscovery(SERVICE_ID, discoveryCallback, options)
            .addOnSuccessListener(v -> { discovering = true; call.resolve(); })
            .addOnFailureListener(e -> call.reject("Could not search for rooms: " + e.getMessage()));
    }

    @PluginMethod
    public void stopDiscovery(PluginCall call) {
        if (discovering) { client().stopDiscovery(); discovering = false; }
        call.resolve();
    }

    @PluginMethod
    public void connectTo(final PluginCall call) {
        String id = call.getString("id");
        myName = call.getString("name", "Player");
        if (id == null) { call.reject("No room selected"); return; }
        client().requestConnection(myName, id, lifecycle)
            .addOnSuccessListener(v -> call.resolve())
            .addOnFailureListener(e -> call.reject("Could not join: " + e.getMessage()));
    }

    /* ---------------- messages ---------------- */

    @PluginMethod
    public void send(PluginCall call) {
        String data = call.getString("data");
        if (data == null || remoteId == null) { call.resolve(); return; }
        byte[] bytes = data.getBytes(StandardCharsets.UTF_8);
        client().sendPayload(remoteId, Payload.fromBytes(bytes));
        call.resolve();
    }

    @PluginMethod
    public void stopAll(PluginCall call) {
        stopAllInternal();
        call.resolve();
    }

    private void stopAllInternal() {
        try {
            if (client != null) {
                if (advertising) client.stopAdvertising();
                if (discovering) client.stopDiscovery();
                client.stopAllEndpoints();
            }
        } catch (Exception ignored) { }
        advertising = false;
        discovering = false;
        remoteId = null;
    }

    @Override
    protected void handleOnDestroy() {
        stopAllInternal();
        super.handleOnDestroy();
    }

    /* ---------------- callbacks ---------------- */

    private final EndpointDiscoveryCallback discoveryCallback = new EndpointDiscoveryCallback() {
        @Override
        public void onEndpointFound(@NonNull String endpointId, @NonNull DiscoveredEndpointInfo info) {
            JSObject o = new JSObject();
            o.put("id", endpointId);
            o.put("name", info.getEndpointName());   // the host puts its room details (JSON) in here
            notifyListeners("found", o);
        }

        @Override
        public void onEndpointLost(@NonNull String endpointId) {
            JSObject o = new JSObject();
            o.put("id", endpointId);
            notifyListeners("lost", o);
        }
    };

    private final ConnectionLifecycleCallback lifecycle = new ConnectionLifecycleCallback() {
        @Override
        public void onConnectionInitiated(@NonNull String endpointId, @NonNull ConnectionInfo info) {
            if (remoteId != null) {                       // one opponent only
                client().rejectConnection(endpointId);
                return;
            }
            client().acceptConnection(endpointId, payloadCallback); // both sides accept automatically
        }

        @Override
        public void onConnectionResult(@NonNull String endpointId, @NonNull ConnectionResolution result) {
            if (result.getStatus().isSuccess()) {
                remoteId = endpointId;
                try {
                    if (advertising) { client().stopAdvertising(); advertising = false; }
                    if (discovering) { client().stopDiscovery(); discovering = false; }
                } catch (Exception ignored) { }
                JSObject o = new JSObject();
                o.put("id", endpointId);
                notifyListeners("connected", o);
            } else {
                JSObject o = new JSObject();
                o.put("message", "Connection was not accepted (" + result.getStatus().getStatusCode() + ")");
                notifyListeners("failed", o);
            }
        }

        @Override
        public void onDisconnected(@NonNull String endpointId) {
            if (endpointId.equals(remoteId)) remoteId = null;
            JSObject o = new JSObject();
            o.put("id", endpointId);
            notifyListeners("disconnected", o);
        }
    };

    private final PayloadCallback payloadCallback = new PayloadCallback() {
        @Override
        public void onPayloadReceived(@NonNull String endpointId, @NonNull Payload payload) {
            if (payload.getType() != Payload.Type.BYTES || payload.asBytes() == null) return;
            JSObject o = new JSObject();
            o.put("data", new String(payload.asBytes(), StandardCharsets.UTF_8));
            notifyListeners("data", o);
        }

        @Override
        public void onPayloadTransferUpdate(@NonNull String endpointId, @NonNull PayloadTransferUpdate update) { }
    };
}
