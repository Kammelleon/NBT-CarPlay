// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: which cluster is fitted, 6WA or 6WB

namespace {

void detectCluster() {
    nbt::most::Msg q;
    q.txType = 0; q.varTag = 1; q.varVal = 0;
    q.dst = kKombi; q.src = 0; q.fblock = kFb; q.inst = 0; q.fkt = 0x000; q.opType = 1; q.hdrTag = 0xFFFFu;
    g_most.send(q);
    std::vector<uint8_t> b; put16(b, kArea); b.push_back(1);
    send(0xC04, b);
    for (int w = 0; w < 20 && (!g_probeFktDone || g_probeC04 < 0) && !g_stop; ++w) usleep(100000);
    if ((g_probeFktDone && !g_probeFktHasC01) || g_probeC04 == 0) g_6wa = true;
    printf("[cluster] detected %s (FktIDs=%d C01=%d C04(17)=%d)\n",
           g_6wa ? "6WA" : "6WB", g_probeFktDone, g_probeFktHasC01, g_probeC04);
}

}  // namespace
