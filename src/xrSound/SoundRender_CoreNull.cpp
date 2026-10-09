// net197 (S1): бэкенд без устройства - см. SoundRender_CoreNull.h
#include "stdafx.h"

#include "SoundRender_CoreNull.h"
#include "SoundRender_Formats.h" // net200

void CSoundRender_CoreNull::_initialize()
{
    inherited::_initialize(); // таймеры, bPresent, bReady; голосов и эффектов нет
    // net200: выводить некуда - годится любой файл, лишь бы узнать длину.
    for (u32 n = 1; n <= sound_formats::max_channels; ++n)
        if (sound_formats::supported_channels(n))
            channel_counts |= 1u << n;
    Msg("* SOUND: null backend - no device, sounds are simulated (AI hears them)");
}
