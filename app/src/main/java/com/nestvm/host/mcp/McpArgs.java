package com.nestvm.host.mcp;

import org.json.JSONObject;

/** Strict readers for JSON-RPC tool arguments. */
final class McpArgs {
    private McpArgs() {
    }

    static String stringArg(JSONObject args, String primary, String fallback) {
        String value = args.optString(primary, "");
        return value.isEmpty() ? args.optString(fallback, "") : value;
    }

    static int integerArg(JSONObject args, String name) {
        if (!args.has(name)) {
            throw new IllegalArgumentException(name + " is required");
        }
        Object value = args.opt(name);
        if (!(value instanceof Number)) {
            throw new IllegalArgumentException(name + " must be an integer");
        }
        return ((Number) value).intValue();
    }
}
