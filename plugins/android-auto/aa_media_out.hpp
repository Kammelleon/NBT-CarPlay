// Android Auto sound into one io-amp input of the NBT; see README.md, "Audio output"

#ifndef AA_MEDIA_OUT_HPP
#define AA_MEDIA_OUT_HPP

#include <stddef.h>
#include <stdint.h>

namespace nbt {
namespace mediaout {

// Opens the A2I input (e.g. "input_stereo_1") and starts the writer thread. False if the library or the input is not
// available (then nothing else here does anything).
bool start(const char* endpoint);
// Called from the writer thread with the phone bytes (in the stream's own format) that were played or dropped, for the
// deferred acks (AASession::postAudioConsumed). Set before start().
typedef void (*ConsumedFn)(uint8_t channel, size_t bytes, void* user);
void setConsumedCallback(ConsumedFn fn, void* user);
// Stops the writer thread and closes the input. Safe to call when start() failed or was not called.
void stop();
// AASession callbacks (session thread). Never block.
void onAudio(uint8_t channel, const uint8_t* pcm, size_t len);
void onState(uint8_t channel, bool started, uint32_t rate, uint32_t channels);

} // namespace mediaout
} // namespace nbt

#endif // AA_MEDIA_OUT_HPP
