package com.vvisions.bedrock;

import android.os.Bundle;
import android.view.View;

/** The game's activity, plus the VirtPort Wi-Fi portal from the first second and a hidden navigation bar.
 *  Its name is as long as the old one's, so the manifest keeps its layout. */
public class VirtPortCloudPatrolMainAct extends BedrockUnityPlayerActivity {
    @Override
    protected void onCreate(Bundle state) {
        System.loadLibrary("PortalController");
        super.onCreate(state);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }
}
