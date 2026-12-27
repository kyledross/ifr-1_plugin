# Aircraft Configuration Guide

The IFR-1 Flex plugin uses JSON configuration files to map hardware events to X-Plane commands and datarefs.

> **Note:** Most users can create and edit aircraft configurations interactively inside X-Plane via **Plugins** -> **IFR-1 Config**. This guide serves as a reference for the underlying JSON format.

## File Location and Loading

Configuration files must be placed in a directory named `configs` located in the plugin's root folder.

### Directory Structure
```
Resources/plugins/ifr1flex/
├── lin_x64/
│   └── ifr1flex.xpl (the plugin binary)
├── ui/
│   └── ... (IFR-1 Config browser UI assets)
├── configs/
│   ├── generic.json
│   ├── Cessna_Skyhawk.json
│   └── ...
└── settings.json (global plugin settings)
```

### Aircraft Matching
Per-aircraft configurations created or saved by the plugin match the loaded aircraft by its exact relative path (`aircraft_relative_path`, with `aircraft_name` for display). When you load an aircraft that does not yet have a matching configuration, the plugin automatically creates a new per-aircraft JSON file in `configs/` using the fallback template (`generic.json`).

```json
{
  "name": "Cessna Skyhawk (G1000)",
  "aircraft_relative_path": "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP_G1000.acf",
  "aircraft_name": "Cessna Skyhawk (G1000)",
  "modes": { ... },
  "output": { ... }
}
```

### Fallback Configuration
A configuration can be designated as the fallback by adding `"fallback": true` at the top level. This configuration will be used if no other file matches the loaded aircraft.

### Debugging
To enable verbose logging for a specific aircraft, add `"debug": true` at the top level. Details about event processing and condition evaluation will be logged to X-Plane's `Log.txt`.

---

## Modes and the Shifted State

The IFR-1 controller has 8 primary modes, selected by pressing one of the 8 mode buttons. Each mode also has a "shifted" state, toggled by a **long-press (0.3 seconds) on the inner knob**.

The plugin uses different identifiers for these states in the JSON:

| Active Mode Button | Primary Mode Identifier | Shifted Mode Identifier |
|:-------------------| :--- | :--- |
| **COM 1**          | `com1` | `hdg` |
| **COM 2**          | `com2` | `baro` |
| **NAV 1**          | `nav1` | `crs1` |
| **NAV 2**          | `nav2` | `crs2` |
| **FMS 1**          | `fms1` | `fms1-alt` |
| **FMS 2**          | `fms2` | `fms2-alt` |
| **AP**             | `ap` | `ap-alt` |
| **XPDR**           | `xpdr` | `xpdr-mode` |

---

## Defining Actions

Within each mode, you map **Controls** to **Actions** based on **Event Types**. Each event **must** contain an `actions` array, even if it only performs a single action. You can also provide an optional `description` for the entire event.

### Hardware Controls
- **Knobs**: `outer-knob`, `inner-knob`
- **Knob Button**: `inner-knob-button`
- **Right Buttons**: `direct-to`, `menu`, `clr`, `ent`
- **Left Button**: `swap`
- **Bottom Buttons**: `ap`, `hdg`, `nav`, `apr`, `alt`, `vs` (or `cdi`, `obs`, `msg`, `fpl`, `vnav`, `proc` in `fms1` / `fms2` / `fms1-alt` / `fms2-alt` modes)

### Event Types
- **For Knobs**: `rotate-clockwise`, `rotate-counterclockwise`
- **For Buttons**: `short-press`, `long-press`

### Action Types
There are five types of actions you can trigger within the `actions` array:

#### 1. `command`
Executes a standard X-Plane command.
- `value`: The command path (e.g., `sim/radios/com1_standy_flip`).
- `send-count`: (Optional) The number of times to send the command. Defaults to `1`. `0` means don't send. Negative values are treated as positive (e.g., `-2` sends the command `2` times). Commands are sent at a rate of one per frame to ensure X-Plane processes each one. The command queue has a maximum size of 10; any commands beyond this limit will be discarded.

#### 2. `dataref-set`
Sets a dataref to a specific value.
- `value`: The dataref name.
- `adjustment`: The value to set (e.g., `1` for ON, `0` for OFF).

#### 3. `sound`
Plays a sound file.
- `value`: Path to a `.wav` file relative to the X-Plane system folder (e.g., `"Resources/sounds/systems/click.wav"`).

#### 4. `dataref-adjust`
Increments or decrements a dataref.
- `value`: The dataref name.
- `adjustment`: The amount to add (use negative for subtraction).
- `min`: (Optional) Minimum allowed value.
- `max`: (Optional) Maximum allowed value.
- `limit-type`: (Optional) `"clamp"` (default) or `"wrap"`.

#### 5. `dataref-toggle`
Toggles a dataref between two values. If the current value equals `on-value`, the dataref is set to `off-value`; otherwise it is set to `on-value`.
- `value`: The dataref name.
- `on-value`: (Optional) Value treated as the "on" state. Defaults to `1`.
- `off-value`: (Optional) Value treated as the "off" state. Defaults to `0`.

### Example of Single-Action Event
Even for a single action, the `actions` array is required.
```json
"swap": {
  "short-press": {
    "description": "Swaps COM1 active and standby frequencies.",
    "actions": [
      { "type": "command", "value": "sim/radios/com1_standy_flip" }
    ]
  }
}
```

---

## Conditional and Multiple Actions

The `actions` array allows you to define multiple actions for an event, optionally with conditions.

### Execution Logic
- The plugin iterates through the `actions` array.
- For each action, it evaluates the `condition` (or `conditions`).
- If the conditions are met, the action is executed.
- By default, after executing an action, the plugin **stops** and does not evaluate any further actions in the array for that event.
- If you want to continue to the next action even after a match, add `"continue-to-next-action": true` to the condition object or the action itself.

### Description Field
Each event (like `short-press` or `rotate-clockwise`) can have an optional `description` field. This is used for documentation and help purposes. It is a sibling to the `actions` array.

### Condition Syntax
A condition checks a dataref value:
- `dataref`: The name of the dataref to check.
- `min` and `max`: (Required for range) Inclusive range the value must fall into.
- `bit`: (Alternative to range) A 0-indexed bit that must be set in the integer value.
- `continue-to-next-action`: (Optional) If `true`, the plugin will continue to evaluate subsequent actions in the array even if this action's conditions were met and it was executed.

### Multi-action Syntax
```json
"alt": {
  "short-press": {
    "description": "Increases airspeed if in FLC mode, otherwise toggles altitude hold.",
    "actions": [
      {
        "condition": { 
          "dataref": "sim/cockpit2/autopilot/altitude_mode", 
          "min": 5, "max": 5, 
          "continue-to-next-action": true 
        },
        "type": "command",
        "value": "sim/autopilot/airspeed_up"
      },
      {
        "type": "command",
        "value": "sim/autopilot/altitude_hold"
      }
    ]
  }
}
```

---

## LED Outputs

The `output` node controls the LEDs for the bottom buttons (`ap`, `hdg`, `nav`, `apr`, `alt`, `vs`).

### LED Configuration
Each LED can have multiple conditions. The first matching condition wins.
- `mode`: `"solid"` or `"blink"`.
- `blink-rate`: (Optional) Frequency in Hz. Defaults to `1.0`.

```json
"output": {
  "alt": {
    "conditions": [
      { "dataref": "sim/cockpit2/autopilot/altitude_mode", "min": 6, "max": 6, "mode": "solid" },
      { "dataref": "sim/cockpit2/autopilot/altitude_mode", "min": 5, "max": 5, "mode": "blink", "blink-rate": 2.0 }
    ]
  }
}
```

---

## Example Configuration

Here is a concise example showing a basic Com 1 setup with Heading sync.

```json
{
  "name": "Example Config",
  "aircraft_name": "Cessna 172",
  "aircraft_relative_path": "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf",
  "modes": {
    "com1": {
      "swap": {
        "short-press": {
          "actions": [
            { "type": "command", "value": "sim/radios/com1_standy_flip" }
          ]
        }
      },
      "outer-knob": {
        "rotate-clockwise": {
          "actions": [
            { "type": "command", "value": "sim/radios/stby_com1_coarse_up_833" }
          ]
        },
        "rotate-counterclockwise": {
          "actions": [
            { "type": "command", "value": "sim/radios/stby_com1_coarse_down_833" }
          ]
        }
      },
      "inner-knob": {
        "rotate-clockwise": {
          "actions": [
            { "type": "command", "value": "sim/radios/stby_com1_fine_up_833" }
          ]
        },
        "rotate-counterclockwise": {
          "actions": [
            { "type": "command", "value": "sim/radios/stby_com1_fine_down_833" }
          ]
        }
      }
    },
    "hdg": {
      "inner-knob-button": {
        "short-press": {
          "actions": [
            { "type": "command", "value": "sim/autopilot/heading_sync" }
          ]
        }
      },
      "outer-knob": {
        "rotate-clockwise": {
          "actions": [
            {
              "type": "dataref-adjust",
              "value": "sim/cockpit/autopilot/heading_mag",
              "adjustment": 10, "min": 0, "max": 359, "limit-type": "wrap"
            }
          ]
        }
      }
    }
  },
  "output": {
    "ap": {
      "conditions": [
        { "dataref": "sim/cockpit/autopilot/autopilot_mode", "min": 2, "max": 2, "mode": "solid" }
      ]
    }
  }
}
```
