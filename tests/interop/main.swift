import Foundation

let planar = CommandLine.arguments[1] == "planar"
let block = Int(CommandLine.arguments[2])!
var initial = sm_settings(version: SM_SETTINGS_VERSION,
    eq_db: (3,-2,1,-4,5,-3,2,-1,4,-5), reverb_mix: 0.375,
    width: 1.5, master_gain: 1.25, crossfeed: 1, output_ceiling_db: 0)
var changed = sm_settings(version: SM_SETTINGS_VERSION,
    eq_db: (-1,4,-3,2,-5,1,-4,3,-2,5), reverb_mix: 0.125,
    width: 0.75, master_gain: 0.625, crossfeed: 0, output_ceiling_db: 0)

func check(_ status: sm_status, line: Int = #line) {
    precondition(status == SM_OK, "line \(line): status \(status)")
}

var handle: OpaquePointer?
check(sm_create(SM_API_VERSION, 48000, 4096, 0, &initial, &handle))
let mixer = handle!
defer { sm_destroy(mixer) }

// Return canonical LR bits, including only valid drain frames.
func render(interrupt: Bool) -> [UInt32] {
    let delay = Int(sm_delay_frames(mixer)), tail = Int(sm_max_tail_frames(mixer))
    precondition(tail <= 192000)
    var bits = [UInt32(delay), UInt32(tail)]
    var a = [Float](repeating: 0, count: block * 2)
    var b = [Float](repeating: 0, count: block)
    func collect(_ count: Int) {
        for i in 0..<count {
            let l = a[planar ? i : 2*i], r = planar ? b[i] : a[2*i+1]
            precondition(abs(l) <= 1 && abs(r) <= 1)
            bits.append(l.bitPattern)
            bits.append(r.bitPattern)
        }
    }
    var frame = 0
    for end in [5011, 16217, 16391] {
        if frame == 5011 { check(sm_set_settings(mixer, &changed)) }
        if frame == 16217 { check(sm_set_settings(mixer, &initial)) }
        while frame < end {
            let n = min(block, end - frame)
            for i in 0..<n {
                let t = frame + i
                let l = Float((t*73) % 1024 - 512) / 256
                let r = Float((t*137 + 31) % 2048 - 1024) / 1024
                if planar { a[i] = l; b[i] = r }
                else { a[2*i] = l; a[2*i+1] = r }
            }
            check(planar ? sm_process_planar(mixer, &a, &b, UInt32(n))
                         : sm_process_interleaved(mixer, &a, UInt32(n)))
            collect(n)
            frame += n
        }
    }
    var drained = 0, finished = false
    while true {
        let capacity = interrupt ? 1 : block
        var written = UInt32.max, done = UInt32.max
        check(planar ? sm_drain_planar(mixer, &a, &b, UInt32(capacity), &written, &done)
                     : sm_drain_interleaved(mixer, &a, UInt32(capacity), &written, &done))
        let n = Int(written)
        precondition(n <= capacity && done <= 1 && (done == 1 || n == capacity))
        for i in n..<capacity {
            precondition(a[planar ? i : 2*i] == 0 && (planar ? b[i] : a[2*i+1]) == 0)
        }
        if finished { precondition(n == 0 && done == 1); break }
        collect(n)
        drained += n
        precondition(drained <= delay + tail)
        if interrupt { return bits }
        finished = done == 1
    }
    precondition(drained >= delay && bits.dropFirst(2).contains { $0 & 0x7fffffff != 0 })
    return bits
}

let fresh = render(interrupt: false)
check(sm_reset(mixer))
precondition(fresh.starts(with: render(interrupt: true)))
check(sm_reset(mixer))
precondition(render(interrupt: false) == fresh)
try fresh.withUnsafeBytes { try FileHandle.standardOutput.write(contentsOf: Data($0)) }
