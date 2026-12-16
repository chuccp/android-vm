/*
 * Copyright (C) 2007 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

package android.preference;

import android.content.Context;
import android.content.SharedPreferences;

/**
 * Used to help create preference hierarchies for an application's settings.
 * The full Android class also manages preference screens; the guest VM currently
 * supplies the shared-preferences entry points used by framework and
 * application code.
 */
public class PreferenceManager {
    private static final String TAG = "PreferenceManager";

    /**
     * Returns the SharedPreferences used by an application's default
     * preference screen.
     */
    public static SharedPreferences getDefaultSharedPreferences(Context context) {
        return context.getSharedPreferences(getDefaultSharedPreferencesName(context),
                getDefaultSharedPreferencesMode());
    }

    /** Returns the name of the default shared preferences file. */
    public static String getDefaultSharedPreferencesName(Context context) {
        return context.getPackageName() + "_preferences";
    }

    /** Returns the default shared preferences mode. */
    public static int getDefaultSharedPreferencesMode() {
        return Context.MODE_PRIVATE;
    }

    private PreferenceManager() {
    }
}
