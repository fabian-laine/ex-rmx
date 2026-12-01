// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Project.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace rmx {

namespace {

constexpr const char* kFormatId = "ex-rmx.project";

juce::String toJuce(const std::string& s) { return juce::String(juce::CharPointer_UTF8(s.c_str())); }
std::string toStd(const juce::String& s) { return s.toStdString(); }

std::string pathToString(const std::filesystem::path& p)
{
    const auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

double num(const juce::var& obj, const char* key, double fallback)
{
    const auto& v = obj[key];
    if (v.isVoid())
        return fallback;
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        throw Error(std::string("Project: field '") + key + "' must be a number");
    return double(v);
}

bool flag(const juce::var& obj, const char* key, bool fallback)
{
    const auto& v = obj[key];
    return v.isVoid() ? fallback : bool(v);
}

std::string str(const juce::var& obj, const char* key, const std::string& fallback)
{
    const auto& v = obj[key];
    return v.isVoid() ? fallback : toStd(v.toString());
}

} // namespace

double Project::lengthBeats() const
{
    double end = 0.0;
    for (const auto& t : tracks)
        for (const auto& c : t.clips)
            end = std::max(end, c.position + c.length);
    return end;
}

Project loadProject(const std::filesystem::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw Error("Cannot open project " + file.string());
    std::stringstream ss;
    ss << in.rdbuf();

    juce::var root;
    const auto parse = juce::JSON::parse(toJuce(ss.str()), root);
    if (parse.failed())
        throw Error("Invalid project JSON: " + toStd(parse.getErrorMessage()));
    if (!root.isObject() || root["format"].toString() != kFormatId)
        throw Error("Not an ex-rmx project (missing \"format\": \"" + std::string(kFormatId) + "\")");
    const int version = int(num(root, "version", 0));
    if (version < 1 || version > Project::kFormatVersion)
        throw Error("Unsupported project version " + std::to_string(version));

    Project p;
    p.name = str(root, "name", p.name);
    p.sampleRate = num(root, "sampleRate", p.sampleRate);
    p.bpm = num(root, "bpm", p.bpm);
    p.masterGainDb = num(root, "masterGainDb", p.masterGainDb);
    if (p.bpm <= 0 || p.bpm > 999)
        throw Error("Project: bpm out of range");
    if (p.sampleRate < 8000 || p.sampleRate > 384000)
        throw Error("Project: sampleRate out of range");

    if (const auto* tracks = root["tracks"].getArray()) {
        for (const auto& t : *tracks) {
            Track track;
            track.name = str(t, "name", "Track");
            track.color = str(t, "color", track.color);
            track.gainDb = num(t, "gainDb", 0.0);
            track.pan = std::clamp(num(t, "pan", 0.0), -1.0, 1.0);
            track.mute = flag(t, "mute", false);
            track.solo = flag(t, "solo", false);
            if (const auto* clips = t["clips"].getArray()) {
                for (const auto& c : *clips) {
                    Clip clip;
                    const auto f = str(c, "file", "");
                    if (f.empty())
                        throw Error("Project: clip without \"file\" in track " + track.name);
                    clip.file = std::filesystem::path(std::u8string(f.begin(), f.end()));
                    clip.position = num(c, "position", 0.0);
                    clip.sourceStart = num(c, "sourceStart", 0.0);
                    clip.length = num(c, "length", 0.0);
                    clip.sourceBpm = num(c, "sourceBpm", 0.0);
                    clip.transpose = num(c, "transpose", 0.0);
                    clip.gainDb = num(c, "gainDb", 0.0);
                    clip.fadeInMs = num(c, "fadeInMs", clip.fadeInMs);
                    clip.fadeOutMs = num(c, "fadeOutMs", clip.fadeOutMs);
                    if (clip.length <= 0)
                        throw Error("Project: clip length must be > 0 in track " + track.name);
                    if (clip.position < 0 || clip.sourceStart < 0)
                        throw Error("Project: negative clip position in track " + track.name);
                    track.clips.push_back(std::move(clip));
                }
            }
            p.tracks.push_back(std::move(track));
        }
    }
    return p;
}

void saveProject(const Project& p, const std::filesystem::path& file)
{
    auto* root = new juce::DynamicObject();
    root->setProperty("format", kFormatId);
    root->setProperty("version", Project::kFormatVersion);
    root->setProperty("name", toJuce(p.name));
    root->setProperty("sampleRate", p.sampleRate);
    root->setProperty("bpm", p.bpm);
    root->setProperty("masterGainDb", p.masterGainDb);

    juce::Array<juce::var> tracks;
    for (const auto& t : p.tracks) {
        auto* to = new juce::DynamicObject();
        to->setProperty("name", toJuce(t.name));
        to->setProperty("color", toJuce(t.color));
        to->setProperty("gainDb", t.gainDb);
        to->setProperty("pan", t.pan);
        to->setProperty("mute", t.mute);
        to->setProperty("solo", t.solo);
        juce::Array<juce::var> clips;
        for (const auto& c : t.clips) {
            auto* co = new juce::DynamicObject();
            co->setProperty("file", toJuce(pathToString(c.file)));
            co->setProperty("position", c.position);
            co->setProperty("sourceStart", c.sourceStart);
            co->setProperty("length", c.length);
            co->setProperty("sourceBpm", c.sourceBpm);
            co->setProperty("transpose", c.transpose);
            co->setProperty("gainDb", c.gainDb);
            co->setProperty("fadeInMs", c.fadeInMs);
            co->setProperty("fadeOutMs", c.fadeOutMs);
            clips.add(juce::var(co));
        }
        to->setProperty("clips", clips);
        tracks.add(juce::var(to));
    }
    root->setProperty("tracks", tracks);

    const auto text = juce::JSON::toString(juce::var(root), juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::multiLine));
    if (file.has_parent_path())
        std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out)
        throw Error("Cannot write project " + file.string());
    out << text.toStdString() << '\n';
}

} // namespace rmx
