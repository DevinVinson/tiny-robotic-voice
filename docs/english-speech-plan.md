# Tiny Robotic Voice — fast, compact English speech

Planning proposal for main at b721cd6. Inputs include the [handoff](trv-research/START-HERE.md), [full roadmap](trv-research/TRV-roadmap.md), [measurement notes](trv-research/study/README.md) and [replay seeds](trv-research/study/cases.jsonl). The research folder is local and untracked. Preserve the snapshot separately and check asset permissions before including any of it in a PR.

## Product decision

Build an offline voice that starts quickly, yields immediately and leaves the CPU and memory available for the host application. A distinctly robotic voice is welcome if words are clear, timing is predictable and repeated use is comfortable. Target modern Apple Silicon and mainstream Linux and Windows laptops on CPU, including with a local LLM running.

**Exploration rule.** Speed and size guide experiments. Agents may exceed any numerical target or investigate a different synthesis technique if they document the tradeoff against the same baseline. Keep correctness, offline operation and interruption behavior intact. Compare first sound, CPU time, total installed bytes, memory and intelligibility together. Retain useful alternatives such as a very small voice alongside a faster one.

**Flite can be the final engine.** Preserve the standard offline build, SLT default, three voices, configuration precedence and JSONL. Compare single-voice builds, including 8 kHz Kal and 16 kHz Kal16. Explore other synthesis approaches in isolated prototypes without adding dependencies to the base build. A more human sound has little value if it costs significant speed or size.

## Evidence and remaining risks

On macOS arm64, main exactly matches the research commit. No tracked modifications were present. Existing `make test` passed core, runtime and real Flite. Compiling the supplied study/probe.cpp against local build objects and running in a temporary directory produced the following results.

| Path | Finding | Consequence |
|---|---|---|
| src/chunker.cpp, include/trv/chunker.h | 221 bytes ending in a period committed all 221. Sentence, newline and following-space handling can exceed 180. A cut at 180 after 179 ASCII bytes bisected € | Enforce a common byte bound for every exit, including flush |
| src/main.cpp, src/miniaudio_output.cpp | 955 bytes committed together produced 40.7392 s of SLT. An entire block must fit a 20 s queue. say bypasses the chunker | No amount of draining can admit that block. Protect both callers and the sink |
| src/streaming_runtime.cpp, src/flite_engine.cpp | A 25-byte prefix ending in 3. committed before 14 arrived. Combined input committed 36 bytes. Idle forces all remaining text after 400 ms. Flite splits again before normalization | Text arrival can change meaning and intonation. Give one planner authority |
| src/streaming_runtime.cpp, tests/test_runtime.cpp | A single worker waits for full PCM. The replacement test releases the old job manually. A thrown synthesis error can still lead to finished and false enqueue can be ignored | Bound compute separately from playback. Define failure as terminal for that turn |
| src/miniaudio_output.cpp | Generation is checked before locking for insertion. Callback uses try-lock and moves deque entries containing vectors. Drain covers software frames only | Recheck on publication, instrument missed callbacks, move reclamation off audio thread and measure physical output |
| src/audio_processing.cpp, src/flite_engine.cpp | Existing gain, trimming, prosody hooks, fades and pauses are tuned for Flite. Voice features are mutable | Serialize Flite access, preserve a control render and isolate neural processing |
| src/voice_settings.cpp, src/main.cpp, Makefile | Model allowlist is Flite-only. Both commands directly instantiate Flite. Apple frameworks, platform guard, POSIX poll and signal pipe constrain portability | Separate selection, platform I/O and device capability from synthesis. Removing a guard alone is insufficient |

The probe produced oversized PCM without opening a device. The stall is inferred from the admission predicate. Existing tests are an incremental local run, not clean builds on other systems. The study's 148 / 341 / 322 ms for Pico / Nano / Nano int4 are warm first-line graph medians on one Linux host with hand-written phones. They exclude text, waiting, playback and contention. Kokoro's 2,490 ms covers one export. No weights are included and no preference winner is established.

## PR 1 — bounded playback for say and stream

One owner, independently releasable with the current build. Keep model selection, new prosody and protocol extensions out. Land tests first on the branch and show they fail for the intended reasons.

1. Extract the one-shot synthesis and delivery loop behind injectable SpeechEngine and AudioSink dependencies. Extract the production frame admission and drain logic so tests can drive it without a device. Keep CLI parsing, status codes and device setup thin. Exercise the same code that ships.
2. In PhraseChunker limit all candidate ends and trailing whitespace to min(size, 180). Prefer useful punctuation then word boundaries. If forced to cut a long token, retreat to a UTF-8 scalar boundary. Allow bounded lookahead to classify punctuation without consuming beyond the limit. Reject invalid UTF-8 at ingress rather than spinning on zero progress. Loop forced flush until exhausted. Keep short say inputs together where safe, skip whitespace without losing byte accounting, and update the header comment.
3. Share a bounded PCM writer between say and stream. Apply existing gain once per synthesized result. Submit contiguous slices no larger than sink capacity, starting with 20–40 ms blocks. Reject impossible individual writes immediately. Never hold runtime state while waiting for queue space. Recheck generation and stop under the queue's publication synchronization. Wake blocked producers on invalidation, stop and device failure. Keep callback work bounded. Emit speaking once at first successful submission, without waiting for the last slice. Drain only after the last write. Preserve the existing interrupt ramp across slice boundaries.
4. Distinguish delivery, cancellation and failure internally. A stale worker must never end the next session. On active failure cancel pending work for that generation, release ownership once, report the existing appropriate error, suppress successful finished and allow a fresh start. Return nonzero for one-shot failure. Document this correction and test clients. A no-progress device fault must have a bounded failure path even with a short final block.
5. Add a characterization test for split 3. + 14 and version fragments. Address semantic ambiguity in the planner PR. Transport slicing alone cannot bound whole-result allocations, solve lexical expansion or accelerate first inference. Track those separately.

| Test surface | Required proof |
|---|---|
| tests/test_core.cpp | Punctuation, newline, runs of spaces, force, 179/180/181, 2–4 byte scalars, no-space tokens, randomized valid inputs. Each cut advances when forced, is valid and ≤180 bytes. Concatenation recovers the input |
| New delivery tests and tests/test_runtime.cpp | Drive both callers with 955 bytes and short input expanding to synthetic >20 s PCM. Use a tiny production queue, virtual consumer, numbered samples and watchdog. Test exact capacity, capacity+1, partial final block, varying drain sizes. Compare every frame in order, enforce high-water bound and completion exactly once |
| Runtime races | Block at full capacity, interrupt, immediately replace, shutdown, throw engine error, reject sink write and freeze drain. Assert prompt control response, no stale publication, no stranded credits, no false success. Verify accepted precedes speaking for triggering append, finished follows drain, seq survives rejected retry |
| Real Flite and device | Render long text with real SLT to virtual drain under deadline, include slow speed and digit expansion. Test a short golden control for unintended changes. Run make test and physical wired long say, stream and interrupt smoke checks before release |

## Contracts for parallel development

Publish a small design and fixture PR alongside safety work. Freeze names and semantics before merging implementations. Only the integration lead changes shared headers, main dispatch and runtime after PR 1. New modules develop against test doubles.

- **Input** carries generation, session and monotonically increasing half-open byte ranges in concatenated accepted UTF-8. Keep 1 MiB lines, 64 KiB total pending text including queued and active work, and ≤20 s queued audio. Reject whole appends before mutation. Track raw, normalized, token and PCM budgets independently. Bound job count and scratch storage. Never log input by default.
- **Span** carries raw range, lexical kind, stability and approved reading alternatives. **Phrase** groups spans with boundary reason, continuation confidence and known right context. Only committed ranges may produce audible speech. Preserve source-to-word-to-phone alignment through expansion. Track intentional omissions under explicit reading policies.
- **Engine request** carries immutable voice, speed, phrase, generation and per-run cancellation state. One worker owns one resident session. A synchronous producer hands borrowed mono PCM views to a bounded writer which copies before return. Distinguish delivered, cancelled and failed. Enforce verified model ID limits including padding after expansion. Replan oversized spans at safe subunits, spell an indivisible identifier in bounded groups or report explicit failure. Never truncate.
- **Output** uses Flite 16 kHz signed PCM. Keep legacy playback unchanged in the base build. For mixed-rate support use one device rate and stateful resampling per generation off callback, gain once with headroom, quantize once. Flush residual frames on finish and discard on interrupt. Use preallocated slots with generation checks on publication and consumption. No callback allocation, destruction, blocking, logging or inference. Track in-flight hardware tail independently.
- **Control** invalidates output immediately, wakes writers and asks the active run to terminate. Check cancellation between Flite units. Bound worst uncancellable work by measured phrase limits. If that fails, evaluate process isolation separately. Keep outstanding counts per generation and a global memory budget. Keep stdout writable by draining client events continuously and test slow readers.
- **Selection** uses one engine family per process, compiled-in voice IDs, effective settings in ready/session_started and capability details in doctor JSON. Preserve existing flag/config priority. Reject unsupported explicit pitch, expression or presets. An explicit missing model fails clearly. Only explicit auto may fall back before speech begins. Never load graph URLs or paths supplied by project text.

## Parallel work and merge sequence

Staff one integration lead and the following independent branches, with separate worktrees and build directories. Reserve evaluation data and final scoring for reviewers outside candidate teams. Each PR supplies a reproducer, fixture IDs, pinned dependencies, failure examples and rollback switch. Use a merge queue for shared files. Avoid parallel changes to vendored Flite.

| Owner | Independent first delivery | Integration dependency and exit |
|---|---|---|
| Safety | PR 1 above | First runtime merge, no neural dependency |
| Replay | tools/bench virtual clock, fake drain, WAV sink and JSON traces | Contract fixtures, then identical real CLI replay and baseline report |
| Intelligibility | Short transcription and comfort checks on unseen prompts | Lock holdout before tuning. Identify actual misunderstandings |
| Flite performance | Profile initialization, synthesis, DSP, copies and polling cost | Report cold and warm timings, CPU per spoken second and peak memory |
| Compact builds | Single-voice variants and link maps in isolated builds | Compare installed bytes and startup against standard release with identical flags |
| English normalization | New frontend scanner, typed spans and spoken forms | Pass fragment and semantic goldens, keep Flite control separate |
| Pronunciation | Minimal overrides for recurring errors in names and technical terms | Measure corrected readings and added bytes per change |
| Planner | New policy module and simulated reserve | Compare timing on replay, then integrate behind switch after safety |
| Audio | Fake cancellable producer, block pool, resampling and fault tests | After safety and fake sink tests, lead integrates runtime |
| Portability | Library-only Flite build, platform I/O abstraction and CI matrix | Coordinate Makefile changes centrally. Verify clean base and optional builds |
| Client | Persistent process client against recorded JSONL | After integration run real replacement, saturation, EOF and teardown |
| Packaging and validation | Asset inventory, rights review, offline installer design, hardware lab | Block unreleasable assets early. Independently reproduce release results |

**Milestone A — reliable control.** PR 1 plus contracts, clean base tests and baseline replays. In parallel collect reference audio, hardware and pronunciation goldens. The research snapshot must remain immutable. Give agents versioned fixture copies.

**Milestone B — choose the smallest usable build.** Benchmark stock, single-voice and optimized Flite variants on identical raw text. Compare cold say and persistent stream. Test on laptop speakers. Publish the size and performance table with intelligibility failures. Use the strongest compact Flite build as the baseline for additional experiments.

**Milestone C — persistent playback.** Replay the same multi-turn script on standard and compact binaries. Demonstrate fragmented decimal, finish, long response, interrupt during synthesis and full queue, immediate replacement and shutdown. Deliver WAVs, timing trace, peak memory and exact build manifest. Headless first, then wired device.

**Milestone D — release candidate.** Freeze speaker, frontend, policy and thread settings. Rebuild offline from pinned assets, run unseen tests and brief listening checks, publish per-device results and known limitations. If a gate fails, return to the identified component and use fresh confirmation prompts after tuning. Keep Flite independently shippable.

## Experiments that decide where to spend the budget

### Make each byte and millisecond accountable

The existing local macOS arm64 build/trv is 14,970,336 bytes (14.28 MiB). This is a working-tree binary, not a clean release measurement. Rebuild a release baseline and capture a link map. Compare standard, SLT-only and Kal16-only targets with identical toolchains. Remove omitted registrations and archives together. Report compiled-in voices in doctor and reject unavailable voices explicitly. Compare dead stripping, size optimization and link-time optimization individually. Measure executable, runtime libraries, data and notices together, plus compressed download separately. Do not estimate savings by adding archive sizes.

Measure process launch, registration of all three voices versus just the selected voice, device setup, first synthesis, DSP, queue wait and final drain. Compare cold say with a resident stream. Preserve ready semantics. Measure the fixed 200 ms post-drain sleep in say separately and replace only with a verified safe playback completion mechanism. Test smaller queue reserves and event-driven wakeups for memory and CPU savings without underruns. Keep 16 kHz mono for Flite and avoid extra conversions. Defer multi-rate support, ONNX dependencies and model packaging until a challenger qualifies.

### English and phrasing

Start with the existing normalizer and Flite lexicon. Fix measured errors in signs, quantities, units, versions, negation, abbreviations and common developer terms. Keep literal content by default. Use small deterministic rules and spoken overrides. Track code size and latency for each change. Accept an accent or unusual stress if listeners understand the words reliably.

Use the 24 supplied scenarios as development seeds. Translate parts into commands, compare concatenated, supplied and randomized valid splits at 0/40/160 ms gaps plus specified stalls. Acknowledge Done! promptly. Hold ambiguous trailing digits and periods until evidence, finish or bounded timeout. After timeout select a documented conservative reading and never replay committed words. Compare immediate safe commits with one-word lookahead and 100/200/400 ms idle on the same arrivals. Prefer the fastest policy that preserves meaning and avoids choppy playback.

Compare the same Flite voice with and without individual processing stages. Use short acknowledgements, technical results, warnings and one longer explanation. Keep inexpensive changes that reduce harshness, clipping or confusing pauses. A robotic timbre alone is never a defect.

## Proposed performance targets and correctness checks

These are provisional engineering targets to calibrate against the clean baseline. Only the current local binary size and probe observations above were measured here.

| Dimension | Release decision |
|---|---|
| Meaning | Start with the 24 development scenarios and 50 unseen critical prompts. No lost or repeated critical words, flipped polarity, wrong signs, quantities or units. Check alternate valid readings by ear |
| Usability | Have five listeners transcribe unseen short messages without seeing the script, then listen for two minutes on laptop speakers. Aim for ≥95% key words correct and at least four comfortable using the voice. Investigate recurring errors. This is a usability screen, not a population estimate |
| Installed size | Initial compact target ≤10 MiB total including required runtime and data. Keep the standard build independently usable. Report size deltas against a clean same-platform release |
| Responsiveness | Aim for p95 ≤150 ms from a complete short append such as Done! to first non-silent callback on a ready laptop and ≤350 ms cold say to sound. Track partial input wait separately |
| Throughput | Aim for p95 compute time / audio duration ≤0.1 on laptop with one synthesis worker under load. Report CPU seconds per spoken minute, LLM throughput loss, starvation, intended silence and underruns separately |
| Interruption | Wired p95 ≤80 ms interrupt receipt to acoustic silence by loopback. Replacement adds ≤100 ms p95 over matched idle starts. No new stale audio beyond declared fade and already submitted device tail. Report Bluetooth separately |
| Memory | Initial compact target ≤64 MiB warm process. Record peak and sustained CPU separately. No leaks or unbounded growth |
| Reliability | 1,000 randomized replacements, 30-minute soak, allocator and race sanitizers where supported, device loss, malformed packs, clean home and blocked network. Successful turns conserve accepted content and frames |

Use opt-in monotonic traces keyed by synthetic fixture ID, generation, sequence, build, pack, device, thread count, queue depth and reason. Record launch, ready, append, stable prefix, commit, frontend complete, inference start, first/last PCM, enqueue, first non-silent callback, interrupt, last stale callback, worker release, replacement and drain. Define silence detector and loopback calibration before experiments. At least 100 starts per latency condition, p50/p95/worst, with fixed LLM workload and idle control. Include M1-class macOS, Linux and Windows x64 laptops, older x86 and Linux arm64 Pi 5 class. Publish lowest passing hardware per pack. Keep virtual timing separate from physical claims.

## Release and escalation decisions

- If Flite meets the product needs, it can ship alongside the standard build. If size misses, inspect linked voice data, dictionaries and runtime overhead first. If speed misses, optimize the largest measured contributor and rerun the paired benchmark.
- If speech is hard to follow, isolate bad text expansion, clipping, pacing and voice choice with identical prompts. Try a different bundled voice before introducing a dependency.
- One possible experiment compares Pico int8 via a separate native CPU harness using the study hashes and ID recipe. Count the runtime, voice data, vocabulary and English frontend. Reject it early if the full package cannot compete on size and speed and Flite already meets usability requirements.
- Persist one child per active client. Wait for ready, serialize appends, retry only explicitly rejected backpressure with the same seq in order. Seq is correlation, not deduplication. Never blindly replay an uncertain write. Finish or interrupt on tool events, drain stdout and shut down cleanly. Update narration integration only where process reuse is supported.
- Inventory redistribution permissions and checksums for shipped assets. Verify clean offline installation, rollback and no telemetry. Publish the measured tradeoffs before considering a new default.
