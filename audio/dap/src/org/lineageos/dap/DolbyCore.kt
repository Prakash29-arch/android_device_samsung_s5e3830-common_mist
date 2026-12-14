/*
 * Copyright (C) 2022 The LineageOS Project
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

package org.lineageos.dap

import android.content.Context
import android.media.AudioManager
import android.media.AudioPlaybackConfiguration
import android.media.audiofx.AudioEffect
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.util.SparseArray
import androidx.preference.PreferenceManager
import java.util.UUID
import org.lineageos.dap.DolbyFragment.Companion.PREF_DOLBY_ENABLE
import org.lineageos.dap.DolbyFragment.Companion.PREF_DOLBY_MODES

object DolbyCore {
    private const val TAG = "SamsungDAP"

    private const val EFFECT_PARAM_PROFILE = 0
    private const val EFFECT_PARAM_REVERT_SPECIFIC_PARAMS = 12
    private const val EFFECT_PARAM_EFF_ENAB = 19
    private const val EFFECT_PARAM_CONTENT_PROC_ENABLE = 21
    private const val EFFECT_PARAM_CONTENT_TYPE = 26

    // dap_proxy in audio_effects.xml
    private val EFFECT_UUID_DAP = UUID.fromString("9d4921da-8225-4f29-aefa-39537a04bcaa")

    const val PROFILE_AUTO = 0
    const val PROFILE_MOVIE = 1
    const val PROFILE_MUSIC = 2
    const val PROFILE_VOICE = 3
    const val PROFILE_GAME = 4
    const val PROFILE_OFF = 5
    const val PROFILE_GAME_1 = 6
    const val PROFILE_GAME_2 = 7
    const val PROFILE_SPACIAL_AUDIO = 8

    private val handler = Handler(Looper.getMainLooper())
    private val effects = SparseArray<AudioEffect>()
    private var audioManager: AudioManager? = null
    private var enabled = false
    private var profile = PROFILE_AUTO

    private val playbackCallback =
        object : AudioManager.AudioPlaybackCallback() {
            override fun onPlaybackConfigChanged(configs: List<AudioPlaybackConfiguration>) {
                updateSessions(configs)
            }
        }

    // stock applies dap as a music stream pre effect on each track session, on the output mix
    // it sees the volume attenuated signal and the volume leveler pumps
    fun init(context: Context) {
        if (audioManager != null) return
        val sharedPrefs = PreferenceManager.getDefaultSharedPreferences(context)
        enabled = sharedPrefs.getBoolean(PREF_DOLBY_ENABLE, false)
        profile =
            PREF_DOLBY_MODES.entries.firstOrNull { sharedPrefs.getBoolean(it.key, false) }?.value
                ?: PROFILE_AUTO
        val am = context.getSystemService(AudioManager::class.java)
        audioManager = am
        am.registerAudioPlaybackCallback(playbackCallback, handler)
        updateSessions(am.activePlaybackConfigurations)
    }

    fun getProfile() = profile

    fun getProfileName(context: Context): String {
        val resourceName = PREF_DOLBY_MODES.filter { it.value == profile }.keys.first()

        return context.resources.getString(
            context.resources.getIdentifier(resourceName, "string", context.packageName)
        )
    }

    fun setProfile(profile: Int) {
        if (this.profile == profile) return
        this.profile = profile
        for (i in 0 until effects.size()) {
            applyProfile(effects.keyAt(i), effects.valueAt(i))
        }
    }

    fun setEnabled(enabled: Boolean) {
        this.enabled = enabled
        audioManager?.let { updateSessions(it.activePlaybackConfigurations) }
    }

    fun isEnabled() = enabled

    private fun updateSessions(configs: List<AudioPlaybackConfiguration>) {
        val live = HashSet<Int>()
        if (enabled) {
            for (config in configs) {
                if (config.audioAttributes.volumeControlStream != AudioManager.STREAM_MUSIC) {
                    continue
                }
                if (config.sessionId > 0) {
                    live.add(config.sessionId)
                }
            }
        }
        for (i in effects.size() - 1 downTo 0) {
            if (effects.keyAt(i) !in live) {
                effects.valueAt(i).release()
                effects.removeAt(i)
            }
        }
        for (session in live) {
            if (effects.get(session) != null) continue
            try {
                val effect =
                    AudioEffect(AudioEffect.EFFECT_TYPE_NULL, EFFECT_UUID_DAP, Int.MAX_VALUE, session)
                effects.put(session, effect)
                applyProfile(session, effect)
            } catch (e: RuntimeException) {
                Log.e(TAG, "failed to attach to session $session", e)
            }
        }
    }

    // stock audioflinger order for apps without a dolby callback, sent only on change since
    // re-sending on a playing stream pops
    private fun applyProfile(session: Int, effect: AudioEffect) {
        try {
            effect.setEnabled(true)
            effect.setParameter(EFFECT_PARAM_EFF_ENAB, 1)
            effect.setParameter(EFFECT_PARAM_PROFILE, profile)
            effect.setParameter(EFFECT_PARAM_REVERT_SPECIFIC_PARAMS, 0)
            effect.setParameter(EFFECT_PARAM_CONTENT_PROC_ENABLE, 1)
            effect.setParameter(EFFECT_PARAM_CONTENT_TYPE, 0)
        } catch (e: RuntimeException) {
            Log.e(TAG, "failed to apply profile on session $session", e)
        }
    }
}
