/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: turns microphone samples into RTP packets */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/capture.h"

void mic_samples(struct mic* m, const short* sm, size_t count, unsigned ch, unsigned rate)
{
    size_t f;
    for (f = 0; f < count; ++f, sm += ch) {
        const int cur = ch > 1 ? (sm[0] + sm[1]) / 2 : sm[0];
        while (m->pos < (unsigned)mic_rate) {   /* outputs between prev and cur */
            int v = (m->prev + (int)((long long)(cur - m->prev) * m->pos / mic_rate)) * m->gain, k;
            if (v > 32767)
                v = 32767;
            if (v < -32768)
                v = -32768;
            for (k = 0; k < mic_channels; ++k)
                m->pkt[m->n * mic_channels + k] = (short)v;
            if (++m->n == m->per_packet) {
                unsigned char nonce[12];
                unsigned i;
                unsigned bytes = m->per_packet * 2 * (unsigned)mic_channels;
                unsigned char* body = (unsigned char*)m->pkt;
                if (m->enc) {
                    const int k = encoder_run(m->enc, m->pkt, m->per_packet, m->opus, sizeof(m->opus));
                    if (k <= 0) {
                        m->n = 0;
                        m->pos += rate;
                        continue;
                    }
                    body = m->opus;
                    bytes = (unsigned)k;
                } else
                    for (i = 0; i + 1 < bytes; i += 2) {   /* to big-endian */
                        const unsigned char t = body[i];
                        body[i] = body[i + 1];
                        body[i + 1] = t;
                    }
                m->wire[0] = 0x80;
                m->wire[1] = (unsigned char)(mic_payload_type & 0x7f);
                put16(m->wire + 2, m->seq & 0xffff);
                put32(m->wire + 4, m->ts);
                memset(m->wire + 8, 0, 4);
                nonce_counter(nonce, m->counter);
                aead_seal(mic_key, nonce, m->wire + 4, 8, body, bytes, m->wire + 12);
                put64le(m->wire + 12 + bytes + 16, m->counter);
                net_sendto(m->s, m->wire, (int)(12 + bytes + 16 + 8), &mic_to);
                ++m->counter;
                ++m->seq;
                m->ts += m->per_packet;
                ++m->sent;
                m->n = 0;
            }
            m->pos += rate;
        }
        m->pos -= (unsigned)mic_rate;
        m->prev = cur;
    }
}
