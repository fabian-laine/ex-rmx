# Project file format, version 1

A project is a UTF-8 JSON file, conventionally `*.rmx.json`, next to (or above) its audio files. Paths are relative to the project file.

```json
{
  "format": "ex-rmx.project",
  "version": 1,
  "name": "Nightdrive remix",
  "sampleRate": 48000,
  "bpm": 128,
  "masterGainDb": 0,
  "tracks": [
    {
      "name": "vocals",
      "color": "#FF7AC6",
      "gainDb": -2,
      "pan": 0,
      "mute": false,
      "solo": false,
      "clips": [
        {
          "file": "stems/vocals.wav",
          "position": 64,
          "sourceStart": 30.21,
          "length": 32,
          "sourceBpm": 124,
          "transpose": 0,
          "gainDb": 0,
          "fadeInMs": 5,
          "fadeOutMs": 5
        }
      ]
    }
  ]
}
```

| Field | Unit | Meaning |
|---|---|---|
| `bpm` | beats/min | project tempo |
| `position` | project beats | where the clip starts on the timeline |
| `sourceStart` | seconds | where the clip starts inside the file |
| `length` | beats | clip length; covers `length` beats of the source, played as `length` project beats |
| `sourceBpm` | beats/min | tempo of the file; `0` disables warping |
| `transpose` | semitones | pitch shift, independent of tempo |
| `pan` | -1 … 1 | balance (centre = unity on both sides) |

Unknown fields are ignored. A file with a higher `version` is rejected.
