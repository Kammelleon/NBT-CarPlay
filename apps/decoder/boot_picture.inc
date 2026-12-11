/* SPDX-License-Identifier: GPL-3.0-only */

/* boot picture checks and decoder drain */
/* Copyright (C) 2026 Valentin Radu */

void boot_picture(void)
{
    if (access(RAM3_NOTICE, F_OK) != 0)
        return;
    if (g_opt.width != 1280 || g_opt.height != 480) {
        decoder_say("boot picture: none (window %dx%d, the notice needs the whole 1280x480)",
            g_opt.width, g_opt.height);
        return;
    }
    if (access("decoder.streamed", F_OK) == 0) {
        decoder_say("boot picture: none (a stream already existed in this boot)");
        return;
    }
    if (access("hmi.ready", F_OK) != 0) {
        decoder_say("boot picture: none (iDrive not ready yet: no hmi.ready from native_service)");
        return;
    }
    const unsigned long before = g_stat.total;
    feed_boot_picture();
    if (g_stat.total == before && g_dec) {
        AVPacket pkt;
        av_init_packet(&pkt);
        pkt.data = 0;
        pkt.size = 0;
        int got = 0;
        if (avcodec_decode_video2(g_dec, g_frame, &got, &pkt) >= 0 && got) {
            ++g_stat.decoded;
            ++g_stat.total;
            picture_out(g_frame);
            if (g_dec->refcounted_frames)
                av_frame_unref(g_frame);
        }
    }
    decoder_say("boot picture: %s, stream %s", g_stat.total > before ? "decoded" : "NOT decoded",
        g_car.ready ? "set up" : "none");
    g_win.last_picture = 0;
    g_win.stale_said = 0;
    decoder_reset();
}
