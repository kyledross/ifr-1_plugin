# IFR-1 Flight Controller Plugin for X-Plane 12 on Linux
Copyright 2026 Kyle D. Ross
See LICENSE for details.

## Disclaimer

This software is not affiliated with, endorsed by, or supported by Octavi GmbH or Laminar Research. All trademarks are the property of their respective owners and are used herein for reference only.

## What is this?

**IFR-1 Flight Controller Plugin** is a native X-Plane plugin that integrates the Octavi IFR-1 hardware controller with X-Plane 12 on Linux. 

The IFR-1 Flight Controller Plugin is designed for maximum flexibility. It uses a JSON-based configuration system that allows you to map hardware events (knob rotations, button presses) to any X-Plane command or dataref. This means you can easily customize the controller for any aircraft, even those with complex custom systems.

### Why not Windows or Mac?
There are already well-established plugins for Windows that provide similar functionality. See the IFR-1's webpage at https://www.octavi.net/ for more information.  As for Mac, I simply don't have the hardware to test it on.  It _may_ work, but I can't guarantee it.

## Your support is appreciated
Creating software takes time and tools.  If you find this plugin helpful, please consider supporting the project at https://buymeacoffee.com/kyledross. Any contribution to help defray costs is greatly appreciated.

## Features

- **Native Performance**: Written in C++ as a native X-Plane plugin for low latency and high reliability.
- **In-Simulator Configuration UI**: Edit per-aircraft button/knob mappings, LED rules, on-screen mode indicator settings, and debug logging directly inside X-Plane via the **IFR-1 Config** window, with command/dataref autocomplete and live hardware capture.
- **Flexible JSON Configuration**: Define your own button mappings and LED logic in JSON files.
- **Per-Aircraft Support**: Automatically loads the matching configuration for the loaded aircraft, or creates a new per-aircraft JSON config from the generic fallback template if none exists.
- **Shifted States**: Supports a "shifted" state (toggled via long-press on the inner knob) to double the available controls in each mode.
- **D-Bus Mode Broadcast**: Broadcasts mode display messages over the Linux D-Bus session bus (`com.kyleross.ifr1flex.ModeDisplay` / `ModeMessage`) regardless of whether the on-screen display is enabled, allowing optional integration with `x52-plugin` to show IFR-1 mode changes on the X52 Pro MFD.
- **Dynamic LED Feedback**: LEDs are driven by aircraft state (datarefs), allowing for accurate status displays even for third-party aircraft.
- **Expandable**: Customize any aircraft in the **IFR-1 Config** window or edit/drop JSON files directly in the `configs` folder.

## Requirements

### Software
- X-Plane 12.4+ on Linux (tested on X-Plane 12.4 running on Ubuntu 24.04 LTS; X-Plane 12.4 / XPLM440 is required for the embedded browser configuration window)

### Hardware
- Octavi IFR-1 USB controller
## Quick Start (Recommended)

The easiest way to install the plugin is to use the provided installation script.

### 1. Download the Plugin
Download the latest release from the [GitHub Releases](https://github.com/kyledross/ifr-1_plugin/releases) page. Download the `ifr-1_plugin_Linux_Install.tar.gz` (or similarly named) archive.

### 2. Unpack the Plugin
Extract the downloaded archive to a temporary directory.

```bash
tar -xzf ifr-1_plugin_Linux_Install.tar.gz
```

### 3. Install the Plugin
Disconnect your IFR-1 device, then run the installation script from the extracted directory:

```bash
./install.sh
```

The script will:
- Locate your X-Plane installation automatically.
- Copy the plugin, configuration UI assets (`ui/`), and default configurations to the correct location.
- Set up necessary `udev` rules so the plugin can communicate with the hardware without root permissions.

### 4. Start X-Plane
After the installation is finished, connect your IFR-1 device and launch X-Plane 12. The plugin will automatically detect your hardware and load the appropriate configuration for your aircraft.

## Updates
To update to a newer version, simply download the new release and run the `install.sh` script again. It will replace the existing plugin and UI assets, install any new default configurations, and preserve your existing configuration files and `settings.json`.

> **Note:** If you are upgrading from a version earlier than `2026.12.06`, older v1 configuration files use the legacy `"aircraft"` pattern array rather than `"aircraft_relative_path"` and will not be matched automatically. You can migrate custom v1 bindings by adding `"aircraft_relative_path"` (or copying their `"modes"` and `"output"` sections into the newly generated per-aircraft config).

## Building and Development

If you prefer to build the plugin yourself, there are two primary ways to build the ifr1flex plugin: using Docker (recommended for a consistent environment) or building locally on your host machine.

### Method 1: Docker Build (Recommended)

This method uses a Docker container to ensure all dependencies and the correct compiler version are used, producing a portable binary compatible with X-Plane 12 on Linux.

**Prerequisites:**
- Docker installed and running.
- Your user added to the `docker` group.

**Build Command:**
```bash
./docker-build.sh
```
The output will be located in `docker-output/ifr1flex.xpl`. See `DOCKER_BUILD.md` for more details.

### Method 2: Local Build

If you prefer to build natively on your host machine (e.g., for IDE integration or faster incremental builds), you must install the required toolchain and dependencies.

#### Toolchain Requirements
- **Compiler**: Clang (with C++23 support)
- **Build System**: CMake 3.25+
- **Build Tools**: `pkg-config`, `git`, `lld`
- **Libraries**:
  - `libudev-dev` (HID communication)
  - `libusb-1.0-0-dev` (USB support)
  - `libdbus-1-dev` (D-Bus session bus broadcast)
  - `libgl1-mesa-dev` (OpenGL support)
- **Python**: Python 3 with `Pillow` (PIL) for resource embedding tools.

#### Installation (Ubuntu 24.04)
Run the following command to install all necessary packages:

```bash
sudo apt update && sudo apt install -y \
    clang \
    lld \
    cmake \
    git \
    pkg-config \
    libudev-dev \
    libusb-1.0-0-dev \
    libdbus-1-dev \
    libgl1-mesa-dev \
    python3 \
    python3-pil
```

#### Build Commands
Once the dependencies are installed, you can use the CMake presets:

```bash
# Configure and build Debug version
cmake --preset debug
cmake --build build/debug

# Run tests
ctest --test-dir build/debug --output-on-failure
```

Use `--preset release` for an optimized build. `build/`, `cmake-build-*`, and `compile_commands.json` are generated artifacts and are not tracked.

See `CONTRIBUTING.md` for development conventions and testing guidance.

## Aircraft Support
The plugin comes with pre-configured support for several aircraft:

- **General Aviation (G1000)**: Optimized for aircraft equipped with Garmin G1000 units, like the Cessna 172 G1000 and Cirrus SR22.
- **General Aviation (G430/G530)**: For aircraft using standard Garmin 430/530 units.
- **Beechcraft King Air/Baron**: Tailored for the default Beechcraft models.
- **McDonnell-Douglas MD-80**: Basic controls for the MD-80 series.
- **Piper Cub**: Simple controls for the classic Cub.
- **Schleicher ASK 21**: Glider-specific configuration.
- **Generic Fallback**: A broad configuration that works with most standard X-Plane aircraft.

### Adding New Aircraft
When you load an aircraft that does not yet have a dedicated configuration, the plugin automatically creates a per-aircraft JSON file in `Resources/plugins/ifr1flex/configs/` using the generic fallback template. You can then customize it directly inside X-Plane using the **IFR-1 Config** window, or edit the JSON file manually. For details on the JSON schema, see the [Aircraft Configuration Guide](documentation/aircraft_configs.md).

## Functionality
While the specific behavior of each button and knob is defined by the JSON configuration, most default configs follow a standard layout:

- **Mode Selection**: Press mode buttons to choose the mode that you will be working with (COM1, NAV1, FMS1, etc.).
- **Shifted Modes**: Long-press the **inner knob** (for ~0.5s) to toggle the shifted state. For example, in COM1 mode, shifting will take you to HDG mode.  Shifted states are printed in blue lettering above the mode buttons on the IFR-1 hardware.
- **Autopilot Controls**: The buttons across the bottom and right are generally mapped to autopilot and FMS functions.
- **LEDs**: The LEDs at the bottom show the status of the corresponding autopilot modes (e.g., AP engaged, ALT hold, etc.).

## Configuration UI (IFR-1 Config)
The plugin provides an in-simulator configuration window. You can open or close it via:
- The X-Plane menu: **Plugins** -> **IFR-1 Config**
- The X-Plane command `com/kyleross/ifr1flex/toggle_config` (**Toggle IFR-1 Config Window**), which can be bound to a keyboard shortcut or joystick button.

### Header & Hardware Capture
The top bar shows the loaded aircraft name, an **Unsaved Changes** indicator when edits are pending, the IFR-1 connection status, the active primary mode, and the current shift state.
- While the **IFR-1 Config** window is open, normal simulator actions from the IFR-1 are suppressed so that pressing a button or turning a knob on the hardware selects (or creates) that control's mapping row in the **Actions** tab.
- When the IFR-1 controller is disconnected, a mode dropdown and clickable **Shift: Off / On** button appear in the header so you can switch modes and edit mappings offline.

### Tabs
- **Actions**: View and edit control mappings for the active mode and shift state.
  - Set an optional **Mode Label** (displayed by the on-screen mode indicator).
  - Add or remove mapping rows (`+ Add Mapping`) and configure one or more actions per event (`command`, `dataref-set`, `dataref-adjust`, `dataref-toggle`, or `sound`), with optional dataref conditions.
  - Command and dataref fields provide autocomplete populated from `Commands.txt`, `DataRefs.txt`, live datarefs, and X-Plane's Local Web API.
  - Use **Copy From** (with optional **Include LEDs**) to copy mappings from another saved aircraft configuration or the generic template into the current draft.
- **LEDs**: Configure top-to-bottom condition rules (`solid` or `blink`) for the six bottom button LEDs (`ap`, `hdg`, `nav`, `apr`, `alt`, `vs`), with live dataref value readouts and rule evaluation previews.
- **Indicator**:
  - **On-Screen Mode Indicator (Global)**: Choose whether and where mode changes and shift-state toggles are briefly displayed on-screen (`disabled` by default, `lower-left`, `lower-right`, `upper-left`, or `upper-right`). This is useful for IFR-1 units with older firmware that does not support blinking mode buttons. Saved to `settings.json` in the plugin's directory.
  - **Diagnostics (Per Aircraft)**: Toggle verbose debug logging to X-Plane's `Log.txt` for the currently loaded aircraft.
- **About**: Displays plugin attribution, disclaimer, project support link/QR code, and the contents of `LICENSE` and `NOTICE`.

### Saving & Discarding
- **Save** validates the configuration, writes changes to disk (`configs/*.json` and `settings.json`), and applies them immediately without restarting X-Plane.
- **Discard** reverts unsaved changes back to the last saved state.

## Troubleshooting

### Device Not Found
- Verify the device is connected by running `lsusb | grep 04d8:e6d6`.
- Ensure the `udev` rules were installed correctly by the `install.sh` script.
- Check X-Plane's `Log.txt` for messages from the `ifr1flex` plugin.

### Plugin Not Loading
- Ensure you are running X-Plane 12.4+ on Linux.
- Check `Log.txt` for any error messages during plugin initialization.
- Verify the plugin binary is installed to `Resources/plugins/ifr1flex/lin_x64/ifr1flex.xpl` and that `Resources/plugins/ifr1flex/ui/` is present alongside it so the **IFR-1 Config** window can load.

## Support
This plugin is a hobby project. If you encounter an issue or have a feature request, please open an issue on the [GitHub Issues](https://github.com/kyledross/ifr-1_plugin/issues) page.

Contributions are welcome! If you create a configuration for a new aircraft, please consider submitting a Pull Request.

## License
See the accompanying `LICENSE` file for details.

