/* nbt_carplay: wired CarPlay on the NBT. Common declarations of its parts (docs/CARPLAY.md).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_CARPLAY_CP_H
#define NBT_CARPLAY_CP_H

#include <stddef.h>

/* ---- cp_util.c: log, time, bytes, random, files ---- */

/* say(): one log line. A call site (its format string) that goes on printing is limited: SAY_BURST lines at once, then
 * one a second; what is left out is counted, and the site's next printed line ends with " (+N more)". say_always():
 * without that limit ("summary:", "stuck:"). */
void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say_always(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void hexdump(const char* what, const void* b, unsigned n);

/* The session's stage for the CarPlay / Android Auto page (2026-12-07): one line in /fs/ram3/nbt-aa-step (native_service
 * removes it when the session is over), "ready" once the first picture arrived (the page shows "Device connected").
 * Only forward: a step of a lower rank than the last one is not written (iAP2 runs again in the AirPlay tunnel).
 * The wired texts (2026-12-09) are worded for the driver and only name stages that last long enough to be read (car
 * logs of 2026-12-08: the link 0.1 s, the iPhone's connection 0.1 s; RECORD came before the screen stream in 4 of 4
 * sessions, so the screen's stage was never written); the wireless texts are as they were. */
enum { STEP_CHIP = 1, STEP_USB, STEP_USB_MODE, STEP_BOARD, STEP_BOARD_READY, STEP_WAIT_PHONE, STEP_PHONE_BT,
       STEP_PAIRING, STEP_TRUST, STEP_LINK, STEP_IDENTIFY, STEP_AUTH, STEP_START, STEP_WIFI, STEP_NETWORK,
       STEP_AIRPLAY_PAIR, STEP_SCREEN, STEP_PICTURE, STEP_READY };
void cp_step(int rank, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
long long ms_now(void);
void sleep_ms(unsigned ms);

void put16(unsigned char* p, unsigned v);
void put32(unsigned char* p, unsigned v);
unsigned get16(const unsigned char* p);
unsigned get32(const unsigned char* p);
void put16le(unsigned char* p, unsigned v);
void put32le(unsigned char* p, unsigned v);
void put64le(unsigned char* p, unsigned long long v);
unsigned get16le(const unsigned char* p);
unsigned get32le(const unsigned char* p);
void tohex(char* out, const unsigned char* b, unsigned n);   /* lower case, out: 2n+1 */

int cp_random_init(void);
void cp_random(void* out, size_t n);
int cp_rng(void* ctx, unsigned char* out, size_t n);   /* Mbed TLS f_rng */
unsigned cp_rand32(void);

/* whole small files; state_*: in the persistent state directory (--state, default below) */
int file_read(const char* path, void* buf, unsigned size);   /* bytes read, -1 */
int file_write(const char* path, const void* data, unsigned n);   /* through name.tmp + rename */
int state_read(const char* name, void* buf, unsigned size);
int state_write(const char* name, const void* data, unsigned n);
void flag_set(const char* path, const char* text);   /* a RAM flag file (text may be 0: empty) */
void airplay_request_ui(const char* url);            /* the iPhone shows that CarPlay app (cp_airplay.c) */
void flag_clear(const char* path);

/* ---- cp_util.c: how far the session came and why it ended, for the log's last line ----
 *   summary: result=<CODE> phase=<PHASE> ran_ms=<n> usb_ms=<n> link_ms=<n> pair_ms=<n> iap2_ms=<n> setup_ms=<n>
 *            first_frame_ms=<n> frames=<n>
 * (one line, ASCII, under 300 characters; a field whose step was not reached is left out). native_service reads what
 * follows "summary: " from the end of this log. Nothing else is written. */

/* The phase: the last step that was reached (it only goes forward; any thread). */
enum {
    PH_START,            /* the program runs: options, random numbers */
    PH_ACP,              /* the chip answered: its certificate is read (acp_open) */
    PH_USB_STACK,        /* connected to the USB stack: waiting for the iPhone (wireless: the bridge board) */
    PH_USB_DEVICE,       /* the USB stack reported it */
    PH_USB_ATTACHED,     /* attached to one of its interfaces */
    PH_CARPLAY_CONFIG,   /* the CarPlay configuration is known (wireless: the board's NCM function) */
    PH_USB_PIPES,        /* usb_open is done: the multiplexor's and NCM's pipes are open */
    PH_NCM,              /* lwIP and the NCM interface are up, its reader runs */
    PH_MUX,              /* the multiplexor answered with its version */
    PH_PAIR_RECORD,      /* a pair record from the state directory is used */
    PH_TRUST_ASKED,      /* the Pair request is out: "Trust" on the iPhone */
    PH_PAIRED,           /* the iPhone accepted the pair record */
    PH_LOCKDOWN,         /* the lockdown session is started (TLS when the iPhone asks for it) */
    PH_CARKIT,           /* connected to the carkit service: iAP2 starts */
    PH_IAP2_LINK,        /* iAP2 link up */
    PH_IAP2_AUTH,        /* iAP2 authentication succeeded */
    PH_IAP2_IDENT,       /* iAP2 identification accepted */
    PH_CARPLAY_START,    /* CarPlayStartSession sent: waiting for the iPhone on the AirPlay port */
    PH_AIRPLAY,          /* the iPhone connected to the AirPlay port */
    PH_AIRPLAY_VERIFIED, /* pair-verify done: the control connection is encrypted */
    PH_AIRPLAY_SETUP,    /* SETUP of the screen stream answered */
    PH_VIDEO,            /* the first frame was written */
    PH_N
};

/* The result: why the program ended. Only its name is printed (the log's last line, "summary: result=..."); the
 * program's exit status stays 0 / 1 / 2 as it always was. */
enum {
    CP_R_NONE = 0,                /* nothing noted yet (never printed) */
    CP_R_UNKNOWN = 1,             /* an end no place below noted */
    CP_R_USAGE = 2,               /* wrong arguments */
    CP_R_NO_RANDOM = 3,           /* the random number generator did not start */
    CP_R_ACP_FAIL = 4,            /* the authentication chip: no answer at the start, or no certificate / signature */
    CP_R_NO_THREAD = 5,           /* a thread could not be started */
    CP_R_USB_STACK = 6,           /* no connection to the USB stack */
    CP_R_NO_DEVICE = 7,           /* no iPhone (bridge board) within the wait */
    CP_R_USB_HELD = 8,            /* no interface could be attached: held (EBUSY) */
    CP_R_USB_GONE = 9,            /* no interface could be attached: the device was gone (ENODEV) */
    CP_R_USB_ATTACH = 10,         /* no interface could be attached: another error */
    CP_R_NO_CARPLAY_CONFIG = 11,  /* no configuration with the multiplexor and NCM after the CarPlay request
                                     (bridge board: no NCM function) */
    CP_R_USB_NOT_REPORTED = 12,   /* after the configuration change the device was not reported again */
    CP_R_MUX_MISSING = 13,        /* the multiplexor's interface or pipes */
    CP_R_NCM_DOWN = 14,           /* the NCM data interface, its pipes, or lwIP's interface */
    CP_R_AIRPLAY_NO_LISTEN = 15,  /* the AirPlay port could not be listened on */
    CP_R_MUX_NO_VERSION = 16,     /* the multiplexor's version exchange failed */
    CP_R_MUX_READ_ERROR = 17,     /* a read from the multiplexor failed */
    CP_R_MUX_BAD_DATA = 18,       /* a multiplexor frame with a bad length, or more than its buffer holds */
    CP_R_TCP_NO_ANSWER = 19,      /* a port on the iPhone (lockdown 62078, carkit) did not answer within 5 s */
    CP_R_TCP_REFUSED = 20,        /* ... refused the connection */
    CP_R_LOCKDOWN_NO_ANSWER = 21, /* a lockdown request was not answered (or its answer not read) */
    CP_R_LOCKDOWN_ERROR = 22,     /* lockdown answered StartSession with an error */
    CP_R_PAIR_FAIL = 23,          /* the pair record could not be made (the iPhone's key, our keys, certificates) */
    CP_R_PAIR_REFUSED = 24,       /* the iPhone answered Pair with an error other than "pending" */
    CP_R_TRUST_TIMEOUT = 25,      /* "Trust" was not answered within 2 minutes */
    CP_R_TLS_FAIL = 26,           /* a TLS handshake (lockdown session, carkit), or our identity for it */
    CP_R_CARKIT_NO_SERVICE = 27,  /* StartService com.apple.carkit.service failed or gave no port */
    CP_R_IAP2_LINK_ENDED = 28,    /* wired iAP2: the carkit connection ended, or nothing could be written to it */
    CP_R_IAP2_RESET = 29,         /* wired iAP2: the iPhone reset the link */
    CP_R_IAP2_TIMEOUT = 30,       /* wired iAP2: no identification within 60 s */
    CP_R_IAP2_AUTH_FAIL = 31,     /* wired iAP2: the iPhone answered AuthenticationFailed */
    CP_R_IAP2_IDENT_REJECTED = 32,/* wired iAP2: the identification was rejected twice */
    CP_R_UNPLUGGED = 33,          /* the USB stack reported the removal of the device in use */
    CP_R_STOPPED = 34,            /* SIGTERM or SIGINT */
    CP_R_STOP_AFTER = 35,         /* --stop-after: its step was reached and its seconds are over */
    CP_R_PHONE_SILENT = 36,       /* wireless: nothing on the screen connection for 10 s */
    CP_R_AIRPLAY_OVER = 37,       /* wireless: the AirPlay session ended (5 s without one) */
    CP_R_AIRPLAY_NO_CONNECTION = 38, /* wireless: the iPhone did not come to the AirPlay port within 30 s */
    CP_R_RELAY_FAIL = 39,         /* wireless: the relay's port, greeting or lines */
    CP_R_RELAY_ENDED = 40,        /* wireless: the relay ended before an iPhone came */
    CP_R_IAP2_BT_FAIL = 41,       /* wireless: iAP2 over Bluetooth ended without authentication and AirPlay session */
    CP_R_RANDOM_FAILED = 42,      /* the random number generator failed while running (the program aborts) */
    CP_R_MUX_WRITE_ERROR = 43,    /* the multiplexor's version or a connection request could not be sent */
    CP_R_N
};

/* what the summary line is made of; a time of -1 and frames of -1 are left out */
struct cp_summary {
    int result, phase;
    long long ran_ms;           /* since the start of the program */
    long long usb_ms;           /* PH_USB_STACK -> PH_USB_PIPES: the wait for the iPhone, attach, CarPlay request,
                                   configuration, pipes */
    long long link_ms;          /* PH_USB_PIPES -> PH_CARKIT: lwIP, multiplexor, lockdown, pairing if any, carkit */
    long long pair_ms;          /* inside pair() ("Trust"; part of link_ms), when it ran */
    long long iap2_ms;          /* PH_CARKIT -> PH_CARPLAY_START */
    long long setup_ms;         /* PH_CARPLAY_START -> PH_AIRPLAY_SETUP: the iPhone's connection, AirPlay pairing,
                                   auth-setup, SETUP */
    long long first_frame_ms;   /* start of the program -> PH_VIDEO */
    long long frames;           /* screen frames written, all screen streams of the run */
};

const char* cp_result_name(int result);   /* "UNKNOWN" for a number that is not in the list */
const char* cp_phase_name(int phase);
void cp_begin(void);                      /* the program starts: the times count from here */
void cp_phase(int phase);                 /* this step is reached (a lower one than the current is ignored) */
int cp_phase_now(void);
void cp_fail(int result);                 /* why the program is about to end; only the first one counts. Only where
                                             the end is certain. A plain store: also from the signal handler */
int cp_cause(int otherwise);              /* what cp_fail noted, else `otherwise` */
void cp_pair_time(long long ms);          /* pair() took that long */
int cp_summary_text(char* out, unsigned size, const struct cp_summary* s);   /* the line without the time; length */
void cp_summary(int result, long long frames);   /* the last log line; nothing is logged after it */
void cp_stuck(long long now);             /* from the session's loop in the main thread: "stuck: phase=<PHASE> for
                                             <n> s" when the phase is 30 s old and no frame came, then once a
                                             minute. Only a log line: nothing is ended */

/* ---- options (nbt_carplay.c) ---- */

enum { STOP_NONE, STOP_USB, STOP_IAP2, STOP_NET, STOP_AIRPLAY, STOP_VIDEO };

struct cp_options {
    int width, height, view_height, fps; /* the screen stream and visible view area offered to the iPhone */
    int width_mm, height_mm;
    int stop_after;                    /* STOP_*: debugging, step by step */
    int seconds;                       /* with stop_after: how long that step runs */
    const char* state_dir;
    const char* fifo;                  /* H.264 Annex B for nbt_decoder */
    const char* input;                 /* key lines from nbt_knob */
    const char* pcap;                  /* NCM frames */
    const char* dump;                  /* H.264 copy */
    const char* audio_dump;            /* directory: one WAV per audio stream */
    int audio, mic;
    const char* media_out, *prompt_out;   /* A2I inputs: media, prompts (0 = none) */
    unsigned aux_source;               /* the car's main source of our media input (f6) */
    int knob_invert;
    int wireless;                      /* --wireless: the iPhone over the bridge board (docs/WIRELESS-BRIDGE.md) */
    int pause_hidden;                  /* NBT_AA_BG_FOCUS=1: no frames to the decoder while the page is not on screen */
    char device_id[18], bt_id[18];     /* AirPlay deviceID and bluetoothIDs (wireless: the board's Wi-Fi / BT) */
    int right_hand_drive;              /* /info rightHandDrive: NBT_DRIVE_SIDE=right (native_service, the car's side) */
    int rounded;                       /* "Prefer rounded corners" (carplay.rounded in the package): else square ones */
};
extern struct cp_options g_opt;
extern volatile int g_stop;            /* the whole program ends */
void cp_reached(int step);             /* a --stop-after step is done */

/* ---- cp_acp.c: the car's Apple authentication chip ---- */

int acp_open(void);
int acp_cert(const unsigned char** cert, unsigned* n);
int acp_sign(const unsigned char* challenge, unsigned clen, unsigned char* sig, unsigned* slen);
int acp_major(void);   /* authentication protocol major version (2 = 2.0B/C: SHA-1 digests) */

/* ---- cp_net_*.c: sockets on the iPhone link (lwIP) or the host's (tests) ---- */

struct net_addr {
    unsigned char ip[16];   /* IPv6, or IPv4 in the first 4 bytes (v4 = 1) */
    int v4;
    unsigned short port;
};
int net_init(void);
int net_tcp_listen(unsigned short port, unsigned short* bound);
int net_accept(int s, struct net_addr* peer, int timeout_ms);       /* socket, -2 timeout, -1 error */
int net_recv(int s, void* b, int n, int timeout_ms);                /* bytes, 0 closed, -1 error, -2 timeout */
int net_recv_all(int s, void* b, int n, int timeout_ms);            /* 0, -1 */
int net_send(int s, const void* b, int n);                          /* 0, -1 */
int net_udp(unsigned short port, unsigned short* bound);
int net_recvfrom(int s, void* b, int n, int timeout_ms, struct net_addr* from);
int net_sendto(int s, const void* b, int n, const struct net_addr* to);
int net_peer(int s, struct net_addr* a);
void net_close(int s);
const char* net_text(const struct net_addr* a, char* buf, unsigned size);

/* ---- cp_ncm.c: the CDC NCM link (NTB16) and its lwIP interface ---- */

typedef int (*ncm_send_fn)(void* ctx, const unsigned char* block, unsigned n);
int ncm_start(const unsigned char mac[6], ncm_send_fn send, void* ctx);
void ncm_input(const unsigned char* data, unsigned n);   /* bytes from the bulk IN pipe */
const char* ncm_address(void);                           /* our link-local IPv6 address as text */
void ncm_counts(unsigned long long* in, unsigned long long* out);   /* frames */
unsigned long long ncm_dropped(void);                    /* frames in that were not given to lwIP, blocks left */
void ncm_pcap(const char* path);

/* ---- cp_iap2.c: iAP2 (wired: the carkit service; wireless: Bluetooth through the board, then the AirPlay tunnel) ---- */

struct iap2_carplay {
    const char* address;     /* our IPv6 address on the NCM link */
    unsigned port;           /* AirPlay */
    const char* mac;         /* "aa:bb:cc:dd:ee:ff": the device identifier in CarPlayStartSession */
    const char* public_key;  /* hex Ed25519 */
    const char* source_version;
    unsigned ncm_interface;  /* the NCM control interface (USB host transport component) */
    /* wireless */
    int wireless;
    unsigned char bt_mac[6];         /* the board's Bluetooth address (Bluetooth transport component) */
    const char *ssid, *passphrase;   /* the board's access point */
    unsigned channel, security;      /* security as in 5703: 2 = WPA/WPA2 */
};

/* the bytes of one link: write 0 / -1; read: bytes, 0 = nothing within ms, -1 = ended */
struct iap2_io {
    int (*write)(void* ctx, const unsigned char* b, unsigned n);
    int (*read)(void* ctx, unsigned char* b, unsigned n, unsigned ms);
    void* ctx;
};
enum { IAP2_WIRED, IAP2_BLUETOOTH, IAP2_TUNNEL };
int iap2_run(const struct iap2_io* io, const struct iap2_carplay* cp, int mode);   /* until the link ends;
                                                                                 0 = authenticated */
int usb_gone(void);                                              /* cp_usb.c: the iPhone was unplugged */

/* ---- cp_airplay.c ---- */

#define AIRPLAY_PORT 7000
#define SOURCE_VERSION "950.7.1"
int airplay_identity(void);             /* load or make the Ed25519 identity */
const char* airplay_public_hex(void);
int airplay_start(unsigned short port);
void airplay_hid(unsigned uid, const unsigned char* report, unsigned n);
void airplay_siri(void);
void airplay_night_poll(void);                       /* the iPhone's night mode, once a second (cp_airplay.c) */
void audio_gain_poll(void);                          /* "Audio gain", live RAM / flash poll (cp_audio.c) */
void airplay_key_frame(void);
int airplay_connected(void);            /* the event channel is up */
int airplay_sessions(void);             /* sessions (control connections) so far */
int airplay_open(void);                 /* control connections currently open */
int airplay_active(void);               /* a verified session is open */
const char* airplay_pairing_id(void);
unsigned long long airplay_features(void);
void airplay_wireless(const struct iap2_carplay* cp);   /* wireless: the iAP2 tunnel (stream 130) runs iAP2 with cp */

#define HID_KNOB 0x2a2a2a2bu
#define HID_MEDIA 0x2a2a2a2cu
#define HID_PHONE 0x2a2a2a2du

/* cp_iap2.c: Status of the latest CallStateUpdate (0 none / disconnected, 2 ringing, 4 active, ...) */
extern volatile int g_call_status;

/* ---- cp_screen.c ---- */

int screen_open(const unsigned char key[32], unsigned short* port);
void screen_close(void);
long long screen_last_message(void);   /* ms_now() of the iPhone's last screen message (one comes every second), 0 =
                                          no screen connection */
unsigned screen_frames(void);          /* frames written in this run, all screen streams */

/* ---- cp_audio.c / cp_mic.c ---- */

int audio_start(void);    /* the A2I outputs */
void audio_stop(void);
int audio_stream_open(int type, const char* audio_type, unsigned long long format, unsigned long long connection,
                      const unsigned char key[32], unsigned short* data_port, unsigned short* control_port);
void audio_stream_close(int type);   /* -1: all */
struct bp;
void audio_feedback(struct bp* streams, unsigned long long ntp);
/* cp_codec.c: format bits, decoders (AAC-LC, Opus), the Opus encoder for the microphone */
enum { CODEC_NONE, CODEC_LPCM, CODEC_AAC_LC, CODEC_OPUS };
int audio_format(unsigned long long format, int* codec, int* rate, int* channels);   /* 0 = taken */
const char* codec_name(int codec);
extern volatile int audio_playing;   /* the iPhone's playback state (iAP2 NowPlaying): 1 playing */
extern volatile long long audio_key_ms;   /* the last media key from nbt_knob (cp_input.c): play after a call stops */
void audio_set_playing(int playing); /* cp_iap2.c, from NowPlaying */
void audio_call_state(int on);        /* cp_iap2.c: the iPhone has a call (1) / none (0) */
void input_media_key(unsigned code);  /* cp_input.c: the media HID now (1 play, 2 pause) */
void audio_media_pause(void);        /* a pause key: queued media dropped, arriving media ignored until playing again */
void audio_media_resume(void);       /* a play key: media taken again at once */
void audio_main_audio_active(void);  /* cp_airplay.c: modesChanged gave MainAudio to the iPhone */
void audio_media_skip(void);         /* next / previous while playing: queued media dropped, arriving media ignored
                                        for the iPhone's audio lead (1 s, or /fs/ram3/nbt-cp-skip-ms) */
void audio_track_changed(void);      /* cp_iap2.c: NowPlaying reports another track */
struct decoder;
struct decoder* decoder_open(int codec, int rate, int channels);
int decoder_rate(const struct decoder* d);       /* of the output */
int decoder_channels(const struct decoder* d);
int decoder_run(struct decoder* d, const unsigned char* in, unsigned n, short* out, unsigned max_frames);   /* frames */
void decoder_close(struct decoder* d);
struct encoder;
struct encoder* encoder_open(int rate, int channels);
int encoder_run(struct encoder* e, const short* pcm, unsigned frames, unsigned char* out, unsigned max);   /* bytes */
void encoder_close(struct encoder* e);
void mic_start(const struct net_addr* to, const unsigned char key[32], int codec, int rate, int channels,
               int payload_type, int frames_per_packet, int call);   /* call: audioType telephony */
void mic_stop(void);
int mic_capture_open(void);   /* our own capture is open (cp_tel.c: the microphone is not down yet) */

/* ---- cp_input.c: nbt_knob's key lines ---- */

void input_start(void);

#endif
