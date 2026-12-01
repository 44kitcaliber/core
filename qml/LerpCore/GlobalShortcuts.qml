import QtQuick
import Quickshell
import Quickshell.Hyprland

Scope {
    id: root

    signal spotlightRequested()
    signal spotlightPanelRequested(string mode)

    // appid "lerp" isolates shell binds from portal shortcuts registered by apps.
    GlobalShortcut {
        appid: "lerp"; name: "spotlight"; description: "Open Spotlight"
        onPressed: root.spotlightRequested()
    }
    GlobalShortcut {
        appid: "lerp"; name: "clipboard"; description: "Open clipboard history"
        onPressed: root.spotlightPanelRequested("clip")
    }
    GlobalShortcut {
        appid: "lerp"; name: "emoji"; description: "Open the emoji picker"
        onPressed: root.spotlightPanelRequested("emoji")
    }
    GlobalShortcut {
        appid: "lerp"; name: "settings"; description: "Show or hide Settings"
        onPressed: Surfaces.toggleSettings()
    }
    GlobalShortcut {
        appid: "lerp"; name: "bar-toggle"; description: "Show or hide the menu bar"
        onPressed: Settings.patch("bar", { barEnabled: !(Settings.bar && Settings.bar.barEnabled !== false) })
    }
    GlobalShortcut {
        appid: "lerp"; name: "wallpapers"; description: "Show or hide the wallpaper picker"
        onPressed: WallpaperService.wpToggle()
    }
    GlobalShortcut {
        appid: "lerp"; name: "screenshot-region"; description: "Take a screenshot"
        onPressed: ScreenshotService.shotStart()
    }
    GlobalShortcut {
        appid: "lerp"; name: "force-quit"; description: "Force Quit Applications"
        onPressed: ForceQuitService.toggleManager()
    }
    GlobalShortcut {
        appid: "lerp"; name: "switcher-next"; description: "Switch to the next window"
        onPressed: SwitcherService.next(1)
    }
    GlobalShortcut {
        appid: "lerp"; name: "switcher-prev"; description: "Switch to the previous window"
        onPressed: SwitcherService.next(-1)
    }
    GlobalShortcut {
        appid: "lerp"; name: "switcher-commit"; description: "Commit the window switch when Alt is released"
        onReleased: SwitcherService.commit()
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-volume-up"; description: "Volume up"
        onPressed: AudioService.hwVolume(0.05)
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-volume-down"; description: "Volume down"
        onPressed: AudioService.hwVolume(-0.05)
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-mute"; description: "Mute the output"
        onPressed: AudioService.hwMute()
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-mic-mute"; description: "Mute the microphone"
        onPressed: AudioService.hwMicMute()
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-brightness-up"; description: "Brightness up"
        onPressed: BrightnessService.hwBrightness(0.05)
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-brightness-down"; description: "Brightness down"
        onPressed: BrightnessService.hwBrightness(-0.05)
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-keyboard-up"; description: "Keyboard backlight up"
        onPressed: BrightnessService.hwKeyboard(0.1)
    }
    GlobalShortcut {
        appid: "lerp"; name: "hardware-keyboard-down"; description: "Keyboard backlight down"
        onPressed: BrightnessService.hwKeyboard(-0.1)
    }
    GlobalShortcut {
        appid: "lerp"; name: "media-play-pause"; description: "Play or pause the current player"
        onPressed: MediaKeys.playPause()
    }
    GlobalShortcut {
        appid: "lerp"; name: "media-pause"; description: "Pause the current player"
        onPressed: MediaKeys.pause()
    }
    GlobalShortcut {
        appid: "lerp"; name: "media-next"; description: "Next track"
        onPressed: MediaKeys.next()
    }
    GlobalShortcut {
        appid: "lerp"; name: "media-previous"; description: "Previous track"
        onPressed: MediaKeys.previous()
    }
}
