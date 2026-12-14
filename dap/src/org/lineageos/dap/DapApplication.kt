/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.dap

import android.app.Application

class DapApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        DolbyCore.init(this)
    }
}
