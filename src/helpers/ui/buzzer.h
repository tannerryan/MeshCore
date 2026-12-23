#pragma once

#include <Arduino.h>
#include <NonBlockingRtttl.h>

/// Nonblocking buzzer playback controlled by the UI loop.
class genericBuzzer
{
    public:
        /// Configure the buzzer output pin.
        void begin();
        /// Start nonblocking playback of an RTTTL melody.
        void play(const char *melody);
        /// Advance nonblocking melody playback.
        void loop();
        /// Play the configured startup melody when sound is enabled.
        void startup();
        /// Play the configured shutdown melody when sound is enabled.
        void shutdown();
        /// Return whether a melody is still playing.
        bool isPlaying();
        /// Mute or unmute buzzer playback.
        void quiet(bool buzzer_state);
        /// Return whether feedback is muted.
        bool isQuiet();

    private:

        const char *startup_song = "Startup:d=4,o=5,b=160:16c6,16e6,8g6";
        const char *shutdown_song = "Shutdown:d=4,o=5,b=100:8g5,16e5,16c5";

        bool _is_quiet = true;
};
