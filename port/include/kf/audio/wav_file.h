#ifndef KF_AUDIO_WAV_FILE_H
#define KF_AUDIO_WAV_FILE_H

// Sound written to a WAV file as it is made: 16-bit stereo at the mixer's rate.

#include <kf/audio/frame.h>

#include <cstddef>
#include <fstream>
#include <span>
#include <string>

namespace kf {
class WavFile {
public:
    // Replaces the file at path; good() says whether that worked.
    explicit WavFile(const std::string &path);
    ~WavFile();
    WavFile(const WavFile &) = delete;
    WavFile &operator=(const WavFile &) = delete;

    // Adds frames, clipped at full scale. The header's sizes are kept no more
    // than a second behind, so a run that is killed leaves a readable file.
    void write(std::span<const StereoFrame> frames);
    [[nodiscard]] bool good() const { return file_.good(); }

private:
    void write_header();

    std::ofstream file_;
    std::size_t frames_ = 0;
    std::size_t frames_in_header_ = 0;
};
}

#endif // KF_AUDIO_WAV_FILE_H
