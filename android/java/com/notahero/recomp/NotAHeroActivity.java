package com.notahero.recomp;

import org.libsdl.app.SDLActivity;

public class NotAHeroActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "openal", "main" };
    }
    @Override
    protected String[] getArguments() {
        String dir = getIntent().getStringExtra("gamedir");
        return new String[] { dir != null ? dir : "" };
    }
}
