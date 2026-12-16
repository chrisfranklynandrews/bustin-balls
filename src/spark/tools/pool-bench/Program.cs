/*
 * Real-ball pool benchmark for the Spark build: loads the built .spk with
 * a crafted save that owns many balls, closes the boot menu, then measures
 * the cartridge's own CPU use per frame (SparkFrameTimingSnapshot: cycles
 * the Z80 ran rather than halted, percentage of the 306,167-cycle frame,
 * and missed frames) for a fixed number of frames. Used to choose
 * MAX_BALLS in src/spark/Makefile by measurement; see HANDOVER.md.
 *
 * Usage (after `make spark`):
 *   dotnet run --project src/spark/tools/pool-bench [owned] [type] [frames] [warmup]
 *     owned   total owned balls to put in the save (default 256, OWNED_MAX)
 *     type    0 BASIC, 1 HEAVY, 2 POISON, 3 SEEKING, 4 split over all four
 *             (default 3, the busiest ball type)
 *     frames  frames measured, 1..10000000 (default 600)
 *     warmup  frames run before measuring, >= 0 (default 120)
 *
 * Exit status is 0 only if the measurement measured what it claims: the
 * expected real-ball pool (min(owned, MAX_BALLS from src/spark/Makefile))
 * was reached, the boot menu was closed for the whole run, at least 90%
 * of the expected simulation ticks advanced (50/60 per frame), and no
 * VRAM writes were dropped. Missed frames are reported but do not fail
 * the run: the 32-ball build's known 2-3 frame econ_next_stage hitches
 * (HANDOVER.md) count there, and a run that clears stages shows a few.
 * Needs dotnet and the franklyn-spark sibling checkout (Spark.Core).
 */
using System.Globalization;
using System.Text.RegularExpressions;
using Spark.Core;

/* Payload offsets, derived from save_pack's put_* order in
 * src/core/save.c (BN_BYTES=6, PU_COUNT=6, BALL_TYPES=4, UPG_KINDS=2):
 *   header+seq+tunings+pp+diamonds+pu levels+stars+unlocked+prestiges+
 *   best_stage (37) + up_price (36) + star price/mult (48) + dmg/cash
 *   mult (12) = 133 flags; then start_stage/stage (136), cash, levels,
 *   bought (152), run diamonds, bricks destroyed = 168 owned[4].
 * The checksum sits in the last 2 bytes of the 768-byte slot (766),
 * followed by the 5-byte options block = 773-byte payload. If save.c's
 * field order changes, re-derive these (the golden-bytes test in
 * tests/test_save.c pins the layout). */
const int SaveFlagsOffset = 133;
const int SaveStageOffset = 136;
const int SaveBoughtOffset = 152;     /* 4 uint16 bought counts (this run) */
const int SaveOwnedOffset = 168;      /* 4 uint16 owned counts, before the cached prices */
const int SaveChecksumOffset = 766;
const ushort PayloadSize = 768 + 5;

int ownedTotal = 256, type = 3, sampleFrames = 600, warmupFrames = 120;
if (!TryArg(0, ref ownedTotal) || !TryArg(1, ref type) ||
    !TryArg(2, ref sampleFrames) || !TryArg(3, ref warmupFrames))
{
    Console.WriteLine("FAIL: arguments must be integers: [owned] [type] [frames] [warmup]");
    return 1;
}
if (ownedTotal < 1 || ownedTotal > 256)
{
    Console.WriteLine($"FAIL: owned {ownedTotal} is outside 1..256");
    return 1;
}
if (type < 0 || type > 4)
{
    Console.WriteLine("FAIL: type must be 0..3 or 4 (split)");
    return 1;
}
if (sampleFrames < 1 || sampleFrames > 10000000)
{
    Console.WriteLine($"FAIL: frames {sampleFrames} is outside 1..10000000");
    return 1;
}
if (warmupFrames < 0 || warmupFrames > 10000000)
{
    Console.WriteLine($"FAIL: warmup {warmupFrames} is outside 0..10000000");
    return 1;
}

var root = FindRepoRoot();
var spkPath = Path.Combine(root, "src/spark/dist/bustin-balls-spark.spk");
var noiPath = Path.Combine(root, "src/spark/dist/bustin-balls-spark.noi");
if (!File.Exists(spkPath) || !File.Exists(noiPath))
{
    Console.WriteLine($"FAIL: {spkPath} or {noiPath} is missing: run `make spark` first");
    return 1;
}
var makefile = File.ReadAllText(Path.Combine(root, "src/spark/Makefile"));
var maxBallsMatch = Regex.Match(makefile, @"-DMAX_BALLS=(\d+)u?");
if (!maxBallsMatch.Success)
{
    Console.WriteLine("FAIL: -DMAX_BALLS not found in src/spark/Makefile");
    return 1;
}
var expectedMaxBalls = int.Parse(maxBallsMatch.Groups[1].Value, CultureInfo.InvariantCulture);
var spkBytes = File.ReadAllBytes(spkPath);

var symbols = new Dictionary<string, ushort>();
foreach (var line in File.ReadLines(noiPath))
{
    var t = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
    if (t.Length == 3 && t[0] == "DEF" &&
        ushort.TryParse(t[2].Replace("0x", ""), NumberStyles.HexNumber, null, out var addr))
        symbols[t[1]] = addr;
}
ushort Sym(string n) => symbols.TryGetValue(n, out var a) ? a : throw new InvalidOperationException("missing .noi symbol " + n);
byte ByteAt(SparkExternalRunner r, string n) => r.Bus.Read(Sym(n));
ushort WordAt(SparkExternalRunner r, string n)
{
    var a = Sym(n);
    return (ushort)(r.Bus.Read(a) | (r.Bus.Read((ushort)(a + 1)) << 8));
}

/* First boot in memory, close the boot menu (writes a valid save), and take
   that payload as the template for the loaded-ball save. */
var store1 = new SparkInMemorySaveStore();
var first = SparkExternalRunner.Create(spkBytes, store1);
if (!first.IsSuccess)
{
    Console.WriteLine("FAIL: the cartridge did not load");
    return 1;
}
var r1 = first.Runner!;
if (!StepUntil(r1, () => ByteAt(r1, "_g_bb_menu_open") == 1, 4000))
{
    Console.WriteLine("FAIL: first boot never opened the menu");
    return 1;
}
Press(r1, SparkControllerButtons.B);
var payload = ReadPayload(store1, r1.SaveIdentity);
if (payload.Length != PayloadSize || Read16(payload, SaveStageOffset) == 0 ||
    Read16(payload, SaveOwnedOffset) != 1 || Read16(payload, SaveBoughtOffset) != 0 ||
    Read8(payload, SaveFlagsOffset) != 0)
{
    Console.WriteLine($"FAIL: unexpected save template (len={payload.Length}, stage={Read16(payload, SaveStageOffset)}, " +
                      $"owned0={Read16(payload, SaveOwnedOffset)}, bought0={Read16(payload, SaveBoughtOffset)}, flags={Read8(payload, SaveFlagsOffset)})");
    return 1;
}

var counts = new ushort[4];
if (type == 4)
{
    for (var i = 0; i < 4; i++)
        counts[i] = (ushort)(ownedTotal / 4 + (i < ownedTotal % 4 ? 1 : 0));
}
else
{
    counts[type] = (ushort)ownedTotal;
}
for (var i = 0; i < 4; i++)
    Write16(payload, SaveOwnedOffset + i * 2, counts[i]);
FixChecksum(payload);

var store2 = new SparkInMemorySaveStore(new Dictionary<SparkSaveIdentity, byte[]> { [r1.SaveIdentity] = payload });
var loaded = SparkExternalRunner.Create(spkBytes, store2);
if (!loaded.IsSuccess)
{
    Console.WriteLine("FAIL: the crafted cartridge did not load");
    return 1;
}
var runner = loaded.Runner!;
if (!StepUntil(runner, () => ByteAt(runner, "_g_bb_menu_open") == 1, 4000))
{
    Console.WriteLine("FAIL: crafted boot never opened the menu");
    return 1;
}
Press(runner, SparkControllerButtons.B);
for (var i = 0; i < warmupFrames; i++) runner.AdvanceFrame();

var busy = new int[sampleFrames];
var nballsMax = 0;
var stages = new HashSet<ushort>();
var missedStart = runner.Harness.Scheduler.CaptureFrameTiming().MissedFramesTotal;
var droppedStart = runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
var ticksStart = Read32Global(runner, "_g_bb_ticks");
long sum = 0;
var peak = 0;
var aliveMin = 255;
var aliveMax = 0;
var menuSeen = 0;
var tickFrames = 0;
var lastTicks = Read32Global(runner, "_g_bb_ticks");
var workPeak = -1;
var vblankOver = 0;
var heavyFrames = 0;
for (var i = 0; i < sampleFrames; i++)
{
    runner.AdvanceFrame();
    var snap = runner.Harness.Scheduler.CaptureFrameTiming();
    var b = snap.BusyCyclesLastFrame;
    busy[i] = b;
    sum += b;
    if (b > peak) peak = b;
    var vb = runner.Harness.Scheduler.CaptureVBlankBudget();
    if (vb.WorkEndLastFrame is int we && we > workPeak) workPeak = we;
    if (vb.WorkEndLastFrame is int we2 && we2 > SparkVBlankBudgetSnapshot.VBlankCycles) vblankOver++;
    var n = ByteAt(runner, "_g_bb_nballs");
    if (n > nballsMax) nballsMax = n;
    stages.Add(WordAt(runner, "_g_bb_stage"));
    var alive = ByteAt(runner, "_g_bb_alive");
    if (alive < aliveMin) aliveMin = alive;
    if (alive > aliveMax) aliveMax = alive;
    if (ByteAt(runner, "_g_bb_menu_open") != 0) menuSeen++;
    var t = Read32Global(runner, "_g_bb_ticks");
    if (t != lastTicks) tickFrames++;
    if (b > 250000 && heavyFrames < 8)
    {
        heavyFrames++;
        Console.WriteLine($"  heavy frame {i}: busy={b} stage={WordAt(runner, "_g_bb_stage")} alive={alive} " +
                          $"ticks={t} tickFrames={tickFrames}");
    }
    lastTicks = t;
}
var ticksDelta = lastTicks - ticksStart;
var end = runner.Harness.Scheduler.CaptureFrameTiming();
var avg = sum / (double)sampleFrames;
var dropped = runner.Bus.DroppedVramDataWriteOutsideVBlankCount - droppedStart;
var missed = end.MissedFramesTotal - missedStart;
Console.WriteLine($"pool bench: owned={ownedTotal} type={(type == 4 ? "split" : type.ToString())} " +
                  $"nballs={nballsMax} frames={sampleFrames} warmup={warmupFrames}");
Console.WriteLine($"  stages seen: {string.Join(",", stages.OrderBy(s => s))}");
Console.WriteLine($"  busy cycles: avg {avg:F0} ({avg * 100.0 / SparkFrameTimingSnapshot.CyclesPerFrame:F1}% of frame), " +
                  $"peak {peak} ({peak * 100.0 / SparkFrameTimingSnapshot.CyclesPerFrame:F1}%)");
Console.WriteLine($"  recent 60: avg {end.BusyCyclesRecentAverage} ({SparkFrameTimingSnapshot.PercentOfFrame(end.BusyCyclesRecentAverage)}%), " +
                  $"peak {end.BusyCyclesRecentPeak} ({SparkFrameTimingSnapshot.PercentOfFrame(end.BusyCyclesRecentPeak)}%)");
Console.WriteLine($"  missed frames: {missed}, dropped VRAM writes: {dropped}");
Console.WriteLine($"  ticks advanced: {ticksDelta} in {sampleFrames} frames ({tickFrames} frames ticked), " +
                  $"menu_open frames: {menuSeen}, alive {aliveMin}..{aliveMax}");
var vbEnd = runner.Harness.Scheduler.CaptureVBlankBudget();
Console.WriteLine($"  vblank work end peak: {workPeak} ({SparkVBlankBudgetSnapshot.PercentOfVBlank(Math.Max(workPeak, 0))}% of {SparkVBlankBudgetSnapshot.VBlankCycles}), " +
                  $"frames past vblank: {vblankOver}, last: {vbEnd.WorkEndLastFrame}, dma bytes: {vbEnd.DmaVramBytesLastFrame}");
Array.Sort(busy);
Console.WriteLine($"  per-frame cycles: min {busy[0]} p50 {busy[sampleFrames / 2]} p95 {busy[sampleFrames * 95 / 100]} max {busy[^1]}");

/* The exit gate (see header): fail loudly on a measurement that did not
 * measure the pool it claims. Missed frames alone do not fail (stage-load
 * hitches); dropped writes, a wrong pool, a menu left open, or major
 * tick loss do. */
var expectedPool = Math.Min(ownedTotal, expectedMaxBalls);
/* Rounded, for the message only; the gate below compares the exact
   90% fraction without truncating it to zero on very short runs. */
var expectedTicks = (uint)((sampleFrames * 50L + 30) / 60);
var ok = true;
void Gate(bool pass, string what)
{
    if (!pass)
    {
        Console.WriteLine($"FAIL: {what}");
        ok = false;
    }
}
Gate(ByteAt(runner, "_g_bb_done") == 1, "boot checks failed (g_bb_done != 1): CPU figures would describe a broken ROM");
Gate(dropped == 0, $"{dropped} dropped VRAM writes");
Gate(nballsMax == expectedPool, $"expected pool {expectedPool} real balls, saw {nballsMax} (MAX_BALLS in src/spark/Makefile is {expectedMaxBalls})");
Gate(menuSeen == 0, $"menu was open for {menuSeen} measured frames");
Gate((ulong)ticksDelta * 60u >= (ulong)sampleFrames * 45u,
     $"only {ticksDelta} of ~{expectedTicks} expected ticks advanced");
return ok ? 0 : 1;

bool TryArg(int index, ref int value)
{
    if (index >= args.Length) return true;
    return int.TryParse(args[index], out value);
}

bool StepUntil(SparkExternalRunner r, Func<bool> cond, int maxFrames)
{
    for (var i = 0; i < maxFrames && !cond(); i++) r.AdvanceFrame();
    return cond();
}

void Press(SparkExternalRunner r, SparkControllerButtons buttons)
{
    r.SetPendingControllerButtons(0, buttons);
    for (var i = 0; i < 3; i++) r.AdvanceFrame();
    r.SetPendingControllerButtons(0, SparkControllerButtons.None);
    for (var i = 0; i < 2; i++) r.AdvanceFrame();
}

uint Read32Global(SparkExternalRunner r, string n)
{
    var a = Sym(n);
    return (uint)(r.Bus.Read(a) | (r.Bus.Read((ushort)(a + 1)) << 8) |
                  (r.Bus.Read((ushort)(a + 2)) << 16) | (r.Bus.Read((ushort)(a + 3)) << 24));
}

byte Read8(byte[] p, int o) => p.Length > o ? p[o] : (byte)0;
ushort Read16(byte[] p, int o) => (ushort)(Read8(p, o) | (Read8(p, o + 1) << 8));
void Write16(byte[] p, int o, ushort v)
{
    p[o] = (byte)v;
    p[o + 1] = (byte)(v >> 8);
}

void FixChecksum(byte[] p)
{
    byte s1 = 0, s2 = 0;
    for (var i = 0; i < SaveChecksumOffset; i++)
    {
        s1 = (byte)(s1 + p[i]);
        s2 = (byte)(s2 + s1);
    }
    p[SaveChecksumOffset] = s1;
    p[SaveChecksumOffset + 1] = s2;
}

byte[] ReadPayload(ISparkSaveStore store, SparkSaveIdentity identity) =>
    store.Read(identity) is SparkSaveReadPresent present
        ? present.Payload.ToArray()
        : Array.Empty<byte>();

string FindRepoRoot()
{
    var dir = new DirectoryInfo(AppContext.BaseDirectory);
    while (dir is not null && !Directory.Exists(Path.Combine(dir.FullName, ".git"))
           && !File.Exists(Path.Combine(dir.FullName, ".git")))
        dir = dir.Parent;
    return dir?.FullName ?? Directory.GetCurrentDirectory();
}
