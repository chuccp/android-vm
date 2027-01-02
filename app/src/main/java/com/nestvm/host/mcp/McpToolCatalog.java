package com.nestvm.host.mcp;

import org.json.JSONArray;
import org.json.JSONObject;

/** Static MCP tool schemas exposed by tools/list. */
final class McpToolCatalog {
    private McpToolCatalog() {
    }

    static JSONArray definitions() throws Exception {
        JSONArray tools = new JSONArray();
        tools.put(tool("device_status",
                "Return VM device, display and active app/session status.",
                new JSONObject(), new JSONArray()));
        tools.put(tool("list_apps",
                "List installed VM apps with package, version, UID, path and active state.",
                new JSONObject(), new JSONArray()));
        tools.put(tool("app_info",
                "Return metadata for one installed VM app.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename or label")),
                new JSONArray()));
        tools.put(tool("install_app",
                "Install an uploaded or base64 APK into the VM catalog.",
                new JSONObject()
                        .put("upload_id", stringProperty("ID returned by POST /upload"))
                        .put("apk_base64", stringProperty("Base64 APK bytes"))
                        .put("filename", stringProperty("APK filename"))
                        .put("replace", booleanProperty("Replace the same package name"))
                        .put("launch", booleanProperty("Launch after install"))
                        .put("wait_for_ui", booleanProperty("Wait for first rendered UI after launch"))
                        .put("timeout_ms", integerProperty("Launch/UI wait timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("launch_app",
                "Launch an installed VM app by package, APK filename or label.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename or label"))
                        .put("activity", stringProperty("Optional activity class or .RelativeName override"))
                        .put("wait_for_ui", booleanProperty("Wait for first rendered UI"))
                        .put("timeout_ms", integerProperty("UI wait timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("stop_app",
                "Stop the currently running VM app.",
                new JSONObject()
                        .put("package", stringProperty("Expected package name"))
                        .put("name", stringProperty("Expected APK filename")),
                new JSONArray()));
        tools.put(tool("uninstall_app",
                "Stop if needed and remove an installed VM app.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename")),
                new JSONArray()));
        tools.put(tool("pull_app",
                "Return an installed APK as base64.",
                new JSONObject()
                        .put("package", stringProperty("Package name"))
                        .put("name", stringProperty("APK filename"))
                        .put("max_bytes", integerProperty("Maximum APK size", 1, 134_217_728)),
                new JSONArray()));
        tools.put(tool("input_tap",
                "Tap guest display coordinates.",
                new JSONObject()
                        .put("x", integerProperty("X in guest pixels", 0, 20_000))
                        .put("y", integerProperty("Y in guest pixels", 0, 20_000))
                        .put("duration_ms", integerProperty("Tap duration", 1, 60_000)),
                new JSONArray().put("x").put("y")));
        tools.put(tool("input_swipe",
                "Swipe between guest display coordinates.",
                new JSONObject()
                        .put("x1", integerProperty("Start X", 0, 20_000))
                        .put("y1", integerProperty("Start Y", 0, 20_000))
                        .put("x2", integerProperty("End X", 0, 20_000))
                        .put("y2", integerProperty("End Y", 0, 20_000))
                        .put("duration_ms", integerProperty("Swipe duration", 1, 60_000)),
                new JSONArray().put("x1").put("y1").put("x2").put("y2")));
        tools.put(tool("input_text",
                "Append text to the focused guest input field or a selected object id.",
                new JSONObject()
                        .put("text", stringProperty("UTF-8 text; %s is accepted as a space"))
                        .put("object_id", integerProperty("Optional guest object id", 0,
                                Integer.MAX_VALUE))
                        .put("clear", booleanProperty("Replace existing field text")),
                new JSONArray().put("text")));
        tools.put(tool("input_key",
                "Dispatch a key event to the focused guest view.",
                new JSONObject().put("keycode", stringProperty(
                        "Numeric or symbolic keycode, for example 4 or KEYCODE_BACK")),
                new JSONArray().put("keycode")));
        tools.put(tool("input_gamepad",
                "Dispatch joystick/gamepad axes to the focused guest view.",
                new JSONObject()
                        .put("axis_x", numberProperty("Left stick X", -1, 1))
                        .put("axis_y", numberProperty("Left stick Y", -1, 1))
                        .put("axis_z", numberProperty("Right stick/trigger Z", -1, 1))
                        .put("axis_rz", numberProperty("Right stick ZR", -1, 1))
                        .put("hat_x", numberProperty("D-pad X", -1, 1))
                        .put("hat_y", numberProperty("D-pad Y", -1, 1)),
                new JSONArray()));
        tools.put(tool("dump_ui",
                "Dump the live guest UI tree with object ids, state and guest-pixel bounds.",
                new JSONObject()
                        .put("format", new JSONObject().put("type", "string")
                                .put("enum", new JSONArray().put("json").put("xml")))
                        .put("include_invisible", booleanProperty("Include invisible nodes")),
                new JSONArray()));
        tools.put(tool("find_ui",
                "Find visible UI nodes by text, content description or object id.",
                new JSONObject()
                        .put("object_id", integerProperty("Guest object id", 0, Integer.MAX_VALUE))
                        .put("text", stringProperty("Visible text"))
                        .put("content_description", stringProperty("Content description"))
                        .put("contains", booleanProperty("Use substring matching"))
                        .put("limit", integerProperty("Maximum matches", 1, 1_000)),
                new JSONArray()));
        tools.put(tool("tap_ui",
                "Tap a UI node by object id, text or content description.",
                new JSONObject()
                        .put("object_id", integerProperty("Guest object id", 0, Integer.MAX_VALUE))
                        .put("text", stringProperty("Visible text"))
                        .put("content_description", stringProperty("Content description"))
                        .put("contains", booleanProperty("Use substring matching"))
                        .put("index", integerProperty("Match index", 0, Integer.MAX_VALUE)),
                new JSONArray()));
        tools.put(tool("accessibility_action",
                "Invoke a Scene AccessibilityNodeProvider action on a guest node.",
                new JSONObject()
                        .put("object_id", integerProperty("Guest object id", 0, Integer.MAX_VALUE))
                        .put("text", stringProperty("Visible text"))
                        .put("content_description", stringProperty("Content description"))
                        .put("contains", booleanProperty("Use substring matching"))
                        .put("index", integerProperty("Match index", 0, Integer.MAX_VALUE))
                        .put("action", new JSONObject().put("type", "string")
                                .put("enum", new JSONArray()
                                        .put("click").put("long_click").put("focus")
                                        .put("clear_focus").put("accessibility_focus")
                                        .put("clear_accessibility_focus")
                                        .put("set_progress").put("set_text")))
                        .put("value", new JSONObject().put("type", "number"))
                        .put("input_text", stringProperty("Text for set_text")),
                new JSONArray()));
        tools.put(tool("screenshot",
                "Capture the guest display as a PNG MCP image.",
                new JSONObject().put("scale", new JSONObject().put("type", "number")
                        .put("minimum", 0.1).put("maximum", 2.0)),
                new JSONArray()));
        tools.put(tool("read_logs",
                "Read the VM run progress log.",
                new JSONObject()
                        .put("lines", integerProperty("Trailing line count", 1, 5_000))
                        .put("filter", stringProperty("Case-insensitive substring filter")),
                new JSONArray()));
        tools.put(tool("get_properties",
                "Read VM device, display, package and runtime properties.",
                new JSONObject().put("name", stringProperty("Optional property name")),
                new JSONArray()));
        tools.put(tool("wait_for_ui",
                "Wait for a VM app to run, render UI, and optionally contain text.",
                new JSONObject()
                        .put("package", stringProperty("Expected package name"))
                        .put("text", stringProperty("Text to wait for"))
                        .put("contains", booleanProperty("Use substring matching for text"))
                        .put("require_ui", booleanProperty("Require rendered UI"))
                        .put("timeout_ms", integerProperty("Timeout", 100, 120_000)),
                new JSONArray()));
        tools.put(tool("bug_report",
                "Collect VM status, properties, UI hierarchy and logs.",
                new JSONObject().put("lines", integerProperty(
                        "Trailing log lines", 1, 2_000)),
                new JSONArray()));
        return tools;
    }

    private static JSONObject tool(String name, String description,
                                   JSONObject properties, JSONArray required)
            throws Exception {
        return new JSONObject()
                .put("name", name)
                .put("description", description)
                .put("inputSchema", new JSONObject()
                        .put("type", "object")
                        .put("properties", properties)
                        .put("required", required)
                        .put("additionalProperties", false));
    }

    private static JSONObject stringProperty(String description) throws Exception {
        return new JSONObject().put("type", "string").put("description", description);
    }

    private static JSONObject booleanProperty(String description) throws Exception {
        return new JSONObject().put("type", "boolean").put("description", description);
    }

    private static JSONObject integerProperty(String description, int minimum, int maximum)
            throws Exception {
        return new JSONObject().put("type", "integer")
                .put("description", description)
                .put("minimum", minimum)
                .put("maximum", maximum);
    }

    private static JSONObject numberProperty(String description, double minimum,
                                             double maximum) throws Exception {
        return new JSONObject().put("type", "number")
                .put("description", description)
                .put("minimum", minimum)
                .put("maximum", maximum);
    }
}
