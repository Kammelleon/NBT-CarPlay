/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 shared by the boost and torque page and its boost reader. */
#ifndef CORE_CONTRACT_BOOST_AND_TORQUE_H
#define CORE_CONTRACT_BOOST_AND_TORQUE_H

/* <ms> <period_ms> while the page is open; the reader asks the engine only while it is fresh. */
#define RAM3_BOOST_WANT "/fs/ram3/nbt-boost-and-torque-want"
/* <seq> <live_ms> <raw4205> <ambient_ms> <raw4201> from the reader. */
#define RAM3_BOOST_V2 "/fs/ram3/nbt-aa-boost-v2"
/* The reader's process lock: one reader at a time. */
#define RAM3_BOOST_LOCK "/fs/ram3/nbt-aa-boost.lock"
/* The reader's copy in RAM and its log, written by the page's start command. */
#define RAM3_BOOST_READER "/fs/ram3/nbt_boost"
#define RAM3_BOOST_LOG "/fs/ram3/nbt-aa-boost.log"
/* The page's log, and its mark that iDrive loaded it in this head unit boot. */
#define RAM3_BOOST_PAGE_LOG "/fs/ram3/nbt-boost-and-torque.log"
#define RAM3_BOOST_PAGE_LOADED "/fs/ram3/nbt-boost-and-torque-loaded"

#endif
