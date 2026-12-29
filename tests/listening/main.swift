import Foundation

// Native stereo f32, 48 kHz. Flush only enough silence to compensate latency.
let mode = CommandLine.arguments[1]
precondition(["off", "rmp", "bs2b"].contains(mode))
var settings = sm_settings(version: SM_SETTINGS_VERSION,
    eq_db: (0,0,0,0,0,0,0,0,0,0), reverb_mix: 0, width: 1,
    master_gain: 1, crossfeed: mode == "bs2b" ? 1 : 0, output_ceiling_db: 0)
var mixer: OpaquePointer?
precondition(sm_create(SM_API_VERSION, 48000, 4096, 0, &settings, &mixer) == SM_OK)
defer { sm_destroy(mixer) }
let legacy = HeadphoneCrossfeed(sampleRate: 48000)
legacy.snap(enabled: true)
let data = FileHandle.standardInput.readDataToEndOfFile()
precondition(!data.isEmpty && data.count % 8 == 0)
let frames = data.count / 8
let delay = Int(sm_delay_frames(mixer))
var lr = [Float](repeating: 0, count: 2 * (frames + delay))
_ = lr.withUnsafeMutableBytes { data.copyBytes(to: $0) }
var l = [Float](repeating: 0, count: 4096), r = l
for start in stride(from: 0, to: frames + delay, by: 4096) {
    let n = min(4096, frames + delay - start)
    if mode == "rmp" {
        for i in 0..<n { l[i] = lr[2*(start+i)]; r[i] = lr[2*(start+i)+1] }
        legacy.process(left: &l, right: &r, count: n)
        for i in 0..<n { lr[2*(start+i)] = l[i]; lr[2*(start+i)+1] = r[i] }
    }
    lr.withUnsafeMutableBufferPointer { buf in
        precondition(sm_process_interleaved(mixer, buf.baseAddress! + 2*start, UInt32(n)) == SM_OK)
    }
}
lr.withUnsafeBytes { FileHandle.standardOutput.write(Data($0.dropFirst(delay * 8))) }
