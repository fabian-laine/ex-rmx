// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// rmx: command line front-end of the ex-rmx engine (milestone M0).

#include "rmx/Analysis.h"
#include "rmx/Audio.h"
#include "rmx/Player.h"
#include "rmx/Project.h"
#include "rmx/Renderer.h"
#include "rmx/Stretch.h"
#if RMX_WITH_SEPARATION
#include "rmx/Separation.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr const char* kVersion = "0.0.1";

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options; // --key value / --flag
    [[nodiscard]] bool has(const std::string& k) const { return options.count(k) != 0; }
    [[nodiscard]] std::string get(const std::string& k, const std::string& fallback = {}) const
    {
        auto it = options.find(k);
        return it == options.end() ? fallback : it->second;
    }
    [[nodiscard]] double num(const std::string& k, double fallback) const
    {
        auto it = options.find(k);
        if (it == options.end())
            return fallback;
        try {
            return std::stod(it->second);
        } catch (...) {
            throw rmx::Error("--" + k + " expects a number, got '" + it->second + "'");
        }
    }
};

Args parse(int argc, char** argv, int first)
{
    static const std::vector<std::string> flags = { "json", "help" };
    Args a;
    for (int i = first; i < argc; ++i) {
        std::string s = argv[i];
        if (s.rfind("--", 0) == 0) {
            auto key = s.substr(2);
            if (auto eq = key.find('='); eq != std::string::npos) {
                a.options[key.substr(0, eq)] = key.substr(eq + 1);
            } else if (std::find(flags.begin(), flags.end(), key) != flags.end() || i + 1 >= argc) {
                a.options[key] = "1";
            } else {
                a.options[key] = argv[++i];
            }
        } else if (s == "-o" && i + 1 < argc) {
            a.options["output"] = argv[++i];
        } else {
            a.positional.push_back(s);
        }
    }
    return a;
}

rmx::ProgressFn progressBar(const std::string& label)
{
    return [label, last = -1](double f) mutable {
        const int pct = int(std::lround(f * 100.0));
        if (pct != last) {
            last = pct;
            std::fprintf(stderr, "\r%s %3d %%", label.c_str(), pct);
            if (pct >= 100)
                std::fprintf(stderr, "\n");
            std::fflush(stderr);
        }
        return true;
    };
}

std::string fmt(double v, int decimals = 2)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::string clock(double seconds)
{
    const int total = int(seconds);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d.%d", total / 60, total % 60, int((seconds - total) * 10));
    return buf;
}

bool isAudioFile(const fs::path& p)
{
    auto ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".wav" || ext == ".flac" || ext == ".aif" || ext == ".aiff" || ext == ".mp3" || ext == ".ogg";
}

void writeAudio(const fs::path& out, const rmx::AudioData& audio, int bits)
{
    auto ext = out.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (ext == ".flac")
        rmx::writeFlac(out, audio, bits == 16 ? 16 : 24);
    else if (ext == ".wav")
        rmx::writeWav(out, audio, bits == 16 ? rmx::SampleFormat::Int16 : bits == 32 ? rmx::SampleFormat::Float32 : rmx::SampleFormat::Int24);
    else
        throw rmx::Error("Output must be .wav or .flac");
}

// ---------------------------------------------------------------------------

int cmdAnalyze(const Args& a)
{
    if (a.positional.empty())
        throw rmx::Error("usage: rmx analyze <audio-file> [--json]");
    const fs::path file = a.positional[0];
    const auto audio = rmx::loadAudio(file);
    const auto tempo = rmx::estimateTempo(audio);
    const auto key = rmx::estimateKey(audio);
    const auto loud = rmx::measureLoudness(audio);

    if (a.has("json")) {
        std::cout << "{\n"
                  << "  \"file\": \"" << file.filename().string() << "\",\n"
                  << "  \"durationSeconds\": " << fmt(audio.durationSeconds(), 3) << ",\n"
                  << "  \"sampleRate\": " << audio.sampleRate << ",\n"
                  << "  \"channels\": " << audio.numChannels() << ",\n"
                  << "  \"bpm\": " << fmt(tempo.bpm, 2) << ",\n"
                  << "  \"firstBeatSeconds\": " << fmt(tempo.firstBeatSeconds, 4) << ",\n"
                  << "  \"tempoConfidence\": " << fmt(tempo.confidence, 2) << ",\n"
                  << "  \"key\": \"" << key.shortName() << "\",\n"
                  << "  \"camelot\": \"" << key.camelot() << "\",\n"
                  << "  \"keyConfidence\": " << fmt(key.confidence, 2) << ",\n"
                  << "  \"integratedLufs\": " << fmt(loud.integratedLufs, 1) << ",\n"
                  << "  \"truePeakDb\": " << fmt(loud.truePeakDb, 1) << "\n}\n";
        return 0;
    }
    std::cout << file.filename().string() << "\n"
              << "  Duration     " << clock(audio.durationSeconds()) << "  (" << audio.numChannels() << " ch, "
              << int(audio.sampleRate) << " Hz)\n"
              << "  Tempo        " << fmt(tempo.bpm) << " BPM  (first beat at " << fmt(tempo.firstBeatSeconds, 3)
              << " s, confidence " << fmt(tempo.confidence) << ")\n"
              << "  Key          " << key.name() << "  /  " << key.camelot() << "  (confidence " << fmt(key.confidence)
              << ")\n"
              << "  Loudness     " << fmt(loud.integratedLufs, 1) << " LUFS, true peak " << fmt(loud.truePeakDb, 1)
              << " dBTP\n";
    return 0;
}

int cmdTempo(const Args& a)
{
    if (a.positional.size() < 2 || !a.has("to"))
        throw rmx::Error("usage: rmx tempo <in> <out.wav|.flac> --to <bpm> [--from <bpm>] [--semitones <n>]");
    auto audio = rmx::loadAudio(a.positional[0]);
    double from = a.num("from", 0.0);
    if (from <= 0.0) {
        from = rmx::estimateTempo(audio).bpm;
        std::cerr << "Detected tempo: " << fmt(from) << " BPM\n";
    }
    const auto out = rmx::changeTempo(audio, from, a.num("to", 0.0), a.num("semitones", 0.0));
    writeAudio(a.positional[1], out, int(a.num("bits", 24)));
    std::cerr << "Wrote " << a.positional[1] << " (" << clock(out.durationSeconds()) << ")\n";
    return 0;
}

int cmdNew(const Args& a)
{
    if (a.positional.empty() || !a.has("output"))
        throw rmx::Error("usage: rmx new <audio-file|stems-dir> -o <project.rmx.json> [--bpm <target>] [--name <name>]");
    const fs::path input = a.positional[0];
    const fs::path out = a.get("output");
    const fs::path projectDir = fs::absolute(out).parent_path();

    std::vector<fs::path> files;
    if (fs::is_directory(input)) {
        for (const auto& e : fs::directory_iterator(input))
            if (e.is_regular_file() && isAudioFile(e.path()))
                files.push_back(e.path());
        std::sort(files.begin(), files.end());
    } else {
        files.push_back(input);
    }
    if (files.empty())
        throw rmx::Error("No audio files in " + input.string());

    // Analyse the sum of all stems: that is the original track.
    rmx::AudioData mixdown;
    for (const auto& f : files) {
        auto audio = rmx::loadAudio(f, 44100.0).toStereo();
        if (mixdown.empty()) {
            mixdown = std::move(audio);
            continue;
        }
        for (int c = 0; c < 2; ++c) {
            auto& dst = mixdown.channels[std::size_t(c)];
            const auto& src = audio.channels[std::size_t(c)];
            if (src.size() > dst.size())
                dst.resize(src.size(), 0.0f);
            for (std::size_t i = 0; i < src.size(); ++i)
                dst[i] += src[i];
        }
    }
    if (mixdown.channels[0].size() != mixdown.channels[1].size())
        mixdown.channels[1].resize(mixdown.channels[0].size(), 0.0f);

    const auto tempo = rmx::estimateTempo(mixdown);
    const auto key = rmx::estimateKey(mixdown);
    if (tempo.bpm <= 0)
        throw rmx::Error("Could not detect a tempo");

    const double beatsAvailable = (mixdown.durationSeconds() - tempo.firstBeatSeconds) * tempo.bpm / 60.0;
    const double lengthBeats = std::floor(beatsAvailable / 4.0) * 4.0; // whole bars

    rmx::Project p;
    p.name = a.get("name", input.stem().string() + " remix");
    p.bpm = a.num("bpm", std::round(tempo.bpm));

    static const std::map<std::string, std::string> colors = {
        { "drums", "#FFA94D" }, { "bass", "#5AA9FF" }, { "vocals", "#FF7AC6" }, { "other", "#B79CFF" }
    };
    for (const auto& f : files) {
        rmx::Track t;
        t.name = f.stem().string();
        if (auto it = colors.find(t.name); it != colors.end())
            t.color = it->second;
        rmx::Clip c;
        c.file = fs::relative(fs::absolute(f), projectDir);
        c.position = 0.0;
        c.sourceStart = tempo.firstBeatSeconds;
        c.length = lengthBeats;
        c.sourceBpm = tempo.bpm;
        t.clips.push_back(c);
        p.tracks.push_back(std::move(t));
    }
    rmx::saveProject(p, out);
    std::cout << "Created " << out.string() << "\n"
              << "  Source  " << fmt(tempo.bpm) << " BPM, " << key.name() << " (" << key.camelot() << "), "
              << int(lengthBeats / 4) << " bars\n"
              << "  Project " << fmt(p.bpm) << " BPM, " << p.tracks.size() << " track(s)\n";
    return 0;
}

int cmdRender(const Args& a)
{
    if (a.positional.empty() || !a.has("output"))
        throw rmx::Error("usage: rmx render <project.rmx.json> -o <out.wav|.flac> [--bits 16|24|32] [--peak <dBFS>]");
    const fs::path file = a.positional[0];
    auto project = rmx::loadProject(file);
    rmx::Renderer renderer(std::move(project), fs::absolute(file).parent_path());
    renderer.prepare(progressBar("Preparing clips"));
    auto audio = renderer.renderAll();

    if (a.has("peak")) {
        const double current = rmx::samplePeakDb(audio);
        if (current > -144.0)
            rmx::applyGain(audio, rmx::dbToGain(a.num("peak", -1.0) - current));
    }
    const auto loud = rmx::measureLoudness(audio);
    writeAudio(a.get("output"), audio, int(a.num("bits", 24)));
    std::cout << "Wrote " << a.get("output") << "  " << clock(audio.durationSeconds()) << ", "
              << fmt(loud.integratedLufs, 1) << " LUFS, true peak " << fmt(loud.truePeakDb, 1) << " dBTP\n";
    if (loud.truePeakDb > 0.0)
        std::cout << "  Warning: the mix clips. Lower track gains or use --peak -1\n";
    return 0;
}

int cmdPlay(const Args& a)
{
    if (a.positional.empty())
        throw rmx::Error("usage: rmx play <project.rmx.json> [--from <seconds>]");
    if (!rmx::Player::isAvailable())
        throw rmx::Error("This build has no audio output (install ALSA/JACK development files and rebuild)");
    const fs::path file = a.positional[0];
    rmx::Player player;
    const double rate = player.open();
    rmx::Renderer renderer(rmx::loadProject(file), fs::absolute(file).parent_path(), rate);
    renderer.prepare(progressBar("Preparing clips"));
    std::cerr << "Playing on " << player.deviceName() << " at " << int(rate) << " Hz. Ctrl+C to stop.\n";
    const double total = double(renderer.lengthFrames()) / rate;
    player.start(renderer, a.num("from", 0.0));
    while (player.isPlaying()) {
        std::fprintf(stderr, "\r  %s / %s", clock(player.positionSeconds()).c_str(), clock(total).c_str());
        std::fflush(stderr);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::fprintf(stderr, "\n");
    return 0;
}

#if RMX_WITH_SEPARATION
int cmdSeparate(const Args& a)
{
    if (a.positional.empty() || !a.has("output"))
        throw rmx::Error("usage: rmx separate <audio-file> -o <dir> [--model <file>]");
    const fs::path outDir = a.get("output");
    const auto model = a.has("model") ? fs::path(a.get("model")) : rmx::defaultSeparationModel();
    const auto audio = rmx::loadAudio(a.positional[0]);
    const auto t0 = std::chrono::steady_clock::now();
    const auto stems = rmx::separateStems(audio, model, progressBar("Separating"));
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    for (const auto& stem : stems) {
        const auto path = outDir / (stem.name + ".wav");
        rmx::writeWav(path, stem.audio, rmx::SampleFormat::Float32);
        std::cout << "  " << path.string() << "\n";
    }
    std::cout << "Separated " << clock(audio.durationSeconds()) << " of audio in " << fmt(secs, 1) << " s\n";
    return 0;
}
#endif

void usage()
{
    std::cout << "rmx " << kVersion << " - ex-rmx engine, command line (milestone M0)\n\n"
              << "Usage:\n"
              << "  rmx analyze  <audio> [--json]                     tempo, beat grid, key, loudness\n"
#if RMX_WITH_SEPARATION
              << "  rmx separate <audio> -o <dir> [--model <file>]    split into drums, bass, other, vocals\n"
#endif
              << "  rmx new      <audio|stems-dir> -o <project> [--bpm <n>]   start a remix project\n"
              << "  rmx render   <project> -o <out.wav|.flac> [--bits 16|24|32] [--peak <dBFS>]\n"
              << "  rmx play     <project> [--from <seconds>]          real-time playback\n"
              << "  rmx tempo    <in> <out> --to <bpm> [--from <bpm>] [--semitones <n>]\n"
              << "  rmx version\n\n"
              << "ex-rmx is free software, licensed under the GNU AGPL v3 or later.\n";
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        usage();
        return 1;
    }
    const std::string cmd = argv[1];
    try {
        const auto args = parse(argc, argv, 2);
        if (cmd == "analyze")
            return cmdAnalyze(args);
        if (cmd == "tempo")
            return cmdTempo(args);
        if (cmd == "new")
            return cmdNew(args);
        if (cmd == "render")
            return cmdRender(args);
        if (cmd == "play")
            return cmdPlay(args);
#if RMX_WITH_SEPARATION
        if (cmd == "separate")
            return cmdSeparate(args);
#endif
        if (cmd == "version" || cmd == "--version") {
            std::cout << "rmx " << kVersion << "\n";
            return 0;
        }
        if (cmd == "help" || cmd == "--help" || cmd == "-h") {
            usage();
            return 0;
        }
        std::cerr << "Unknown command: " << cmd << "\n\n";
        usage();
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "\nerror: " << e.what() << "\n";
        return 2;
    }
}
