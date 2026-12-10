// the car microphone to the phone; see README.md, "Microphone"

#ifndef AA_MIC_HPP
#define AA_MIC_HPP

namespace nbt {
class AASession;
namespace mic {

// Loads the A2I library, starts the capture thread and registers for the phone's microphone requests. False if the
// microphone is off or the library is not available (the session then answers the requests without sound).
bool start(AASession& session);
// Ends a running capture and the thread. Safe to call when start() failed or was not called. Before session.stop().
void stop();

} // namespace mic
} // namespace nbt

#endif // AA_MIC_HPP
