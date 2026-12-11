// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// starts the boost reader while the page is shown
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_READER_SPAWN_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_READER_SPAWN_HPP

#include "plugins/boost-and-torque/page/runtime.hpp"
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <unistd.h>

namespace page_reader {
// The reader runs from RAM like the other programs. A second copy ends at once on the reader's own lock, and the
// reader ends by itself after the page has been closed for a while.
const char command[] =
    "R=" RAM3_BOOST_READER "; test -x $R || { cp \"$0\" $R.new && chmod 700 $R.new && mv $R.new $R; }; "
    "export LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib; exec $R --idle-exit 20 >>" RAM3_BOOST_LOG " 2>&1";

// a new process group, no zombie, stdio on /dev/null
inline bool start() {
    if (access(page_runtime::reader_path, X_OK) != 0) return false;
    const int nul = open("/dev/null", O_RDWR);
    if (nul < 0) return false;
    int fdmap[3] = {nul, nul, nul};
    struct inheritance inherit;
    memset(&inherit, 0, sizeof inherit);
    inherit.flags = SPAWN_SETGROUP | SPAWN_SETSIGDEF | SPAWN_SETSIGMASK | SPAWN_NOZOMBIE;
    inherit.pgroup = SPAWN_NEWPGROUP;
    sigfillset(&inherit.sigdefault);
    sigemptyset(&inherit.sigmask);
    char shell[] = "/bin/sh", flag[] = "-c", path[] = "PATH=/bin:/usr/bin:/sbin:/usr/sbin";
    // sh -c takes the next argument as $0: the installed reader
    char* argv[] = {shell, flag, const_cast<char*>(command), const_cast<char*>(page_runtime::reader_path), 0};
    char* envp[] = {path, 0};
    const bool started = spawn(shell, 3, fdmap, &inherit, argv, envp) >= 0;
    close(nul);
    return started;
}
}

#endif
