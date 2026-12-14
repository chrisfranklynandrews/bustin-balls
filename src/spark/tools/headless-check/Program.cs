/*
 * Headless check for the Spark build: runs dist/bustin-balls-spark.spk in
 * the emulator core, with hostile power-on RAM (every low-RAM byte 0xA5,
 * so uninitialised-static bugs cannot hide behind emulator zeroing),
 * reads the game's published globals through the .noi symbols, scripts a
 * pad sequence (menu, run shop buy/sell, page navigation, options), then
 * restarts the cartridge against the same file-backed save root and fails
 * unless the run and options come back.
 *
 * Usage (after `make spark` in src/spark):
 *   dotnet run --project src/spark/tools/headless-check [-- <frames>]
 * Needs dotnet and the franklyn-spark sibling checkout (Spark.Core).
 */
using Spark.Core;

const byte Garbage = 0xA5;
const ushort PayloadSize = 773; /* SAVE_SLOT_SIZE (768) + the 5-byte options block */

var root = FindRepoRoot();
var spk = Path.Combine(root, "src/spark/dist/bustin-balls-spark.spk");
var noi = Path.Combine(root, "src/spark/dist/bustin-balls-spark.noi");
var maxFrames = args.Length > 0 ? int.Parse(args[0]) : 30000;

var symbols = new Dictionary<string, ushort>();
foreach (var line in File.ReadLines(noi))
{
    var t = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
    if (t.Length == 3 && t[0] == "DEF" &&
        ushort.TryParse(t[2].Replace("0x", ""), System.Globalization.NumberStyles.HexNumber, null, out var addr))
        symbols[t[1]] = addr;
}

var saveRoot = Path.Combine(Path.GetTempPath(), "bb-spark-saves-" + Guid.NewGuid().ToString("N"));
Directory.CreateDirectory(saveRoot);

var creation = SparkExternalRunner.Create(File.ReadAllBytes(spk), new SparkHostFileSaveStore(saveRoot));
if (!creation.IsSuccess)
{
    Console.WriteLine("FAIL: the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
var runner = creation.Runner!;
FillLowRamWithGarbage(runner);

byte B(string n) => runner.Bus.Read(symbols[n]);
ushort W(string n)
{
    var a = symbols[n];
    return (ushort)(runner.Bus.Read(a) | (runner.Bus.Read((ushort)(a + 1)) << 8));
}

var failures = 0;
void Expect(string what, bool ok, string detail)
{
    Console.WriteLine($"{(ok ? "OK   " : "FAIL ")}{what}: {detail}");
    if (!ok) failures++;
}

int frames = 0;
ulong lastDropped = 0;
void Step(int n = 1)
{
    for (int i = 0; i < n; i++)
    {
        runner.AdvanceFrame();
        frames++;
        var d = runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
        if (d != lastDropped)
        {
            Console.WriteLine($"     dropped VRAM writes +{d - lastDropped} at frame {frames}");
            lastDropped = d;
        }
    }
}
void Until(Func<bool> cond)
{
    int start = frames;
    while (!cond() && frames - start < maxFrames) Step();
}
void Press(SparkControllerButtons btn)
{
    runner.SetPendingControllerButtons(0, btn);
    Step(3);
    runner.SetPendingControllerButtons(0, SparkControllerButtons.None);
    Step(2);
}

bool SaveWriteOk()
{
    return B("_g_bb_saveio_write_failures") == 0 &&
           (B("_g_bb_saveio_write_status") & 0x01) != 0 &&
           W("_g_bb_saveio_payload_length") == PayloadSize;
}

Until(() => B("_g_bb_done") == 1);
Expect("boot checks done", B("_g_bb_done") == 1, $"g_bb_done={B("_g_bb_done")} at frame {frames}");
Expect("RNG golden 1", W("_g_bb_check_rng_1") == 0x3930, $"0x{W("_g_bb_check_rng_1"):X4} (want 0x3930)");
Expect("RNG golden 2", W("_g_bb_check_rng_2") == 0xA9C0, $"0x{W("_g_bb_check_rng_2"):X4} (want 0xA9C0)");
Expect("world golden", B("_g_bb_world_golden_ok") == 1, $"world_ok={B("_g_bb_world_golden_ok")}");
Expect("econ golden", B("_g_bb_econ_golden_ok") == 1, $"econ_ok={B("_g_bb_econ_golden_ok")}");
Expect("32-bit helper vectors", B("_g_bb_mul_failures") == 0 && B("_g_bb_div_failures") == 0,
    $"mul_fail={B("_g_bb_mul_failures")} div_fail={B("_g_bb_div_failures")}");
Expect("save round trip", B("_g_bb_save_valid") == 1 && B("_g_bb_save_unpack_ok") == 1 &&
    B("_g_bb_save_econ_match") == 1 && B("_g_bb_save_meta_match") == 1,
    $"valid={B("_g_bb_save_valid")} unpack={B("_g_bb_save_unpack_ok")} econ={B("_g_bb_save_econ_match")} meta={B("_g_bb_save_meta_match")}");

Until(() => B("_g_bb_menu_open") == 1);
Expect("menu opens on HELP at boot", B("_g_bb_menu_open") == 1 && B("_g_bb_menu_page") == 5,
    $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")} (want 1/5)");
Press(SparkControllerButtons.B);
Expect("B closes the menu", B("_g_bb_menu_open") == 0, $"open={B("_g_bb_menu_open")}");
Expect("first menu close writes a save", B("_g_bb_saveio_write_count") >= 1 && SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

Until(() => W("_g_bb_stage") >= 2);
Expect("stage 1 clears", W("_g_bb_stage") >= 2, $"stage={W("_g_bb_stage")} at frame {frames}");
Expect("one free ball", W("_g_bb_owned_total") == 1, $"owned={W("_g_bb_owned_total")}");

var ownedBefore = W("_g_bb_owned_total");
Press(SparkControllerButtons.A);
Step(10);
Expect("A buys a ball", W("_g_bb_owned_total") == ownedBefore + 1,
    $"owned {ownedBefore} -> {W("_g_bb_owned_total")}");

Press(SparkControllerButtons.Right);
Press(SparkControllerButtons.Right);
Press(SparkControllerButtons.Right);
Expect("RIGHT x3 selects BALL-", B("_g_bb_panel_act") == 3, $"act={B("_g_bb_panel_act")} (want 3)");
ownedBefore = W("_g_bb_owned_total");
Press(SparkControllerButtons.A);
Step(10);
Expect("A sells a ball", W("_g_bb_owned_total") == ownedBefore - 1,
    $"owned {ownedBefore} -> {W("_g_bb_owned_total")}");

Press(SparkControllerButtons.Start);
Expect("Start opens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Press(SparkControllerButtons.Left);
Press(SparkControllerButtons.Left);
Press(SparkControllerButtons.Left);
Press(SparkControllerButtons.Left);
Expect("LEFT x4 reaches UPGRADES", B("_g_bb_menu_page") == 1, $"page={B("_g_bb_menu_page")} (want 1)");
Step(30);
Press(SparkControllerButtons.A);
Step(10);
Expect("A with no PP is denied, menu stays", B("_g_bb_menu_open") == 1 && B("_g_bb_menu_page") == 1,
    $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");

Press(SparkControllerButtons.Right);
Press(SparkControllerButtons.Right);
Expect("RIGHT x2 reaches OPTIONS", B("_g_bb_menu_page") == 3, $"page={B("_g_bb_menu_page")} (want 3)");
Press(SparkControllerButtons.A);
Step(10);
Expect("A turns sound off", B("_sound_enabled") == 0, $"sound_enabled={B("_sound_enabled")}");
Expect("options write succeeds", SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");
Press(SparkControllerButtons.B);
Expect("B closes again", B("_g_bb_menu_open") == 0, $"open={B("_g_bb_menu_open")}");
Expect("game and options saved before restart", B("_g_bb_saveio_write_count") >= 3 && SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

var firstBootWriteCount = B("_g_bb_saveio_write_count");
var firstBootDropped = runner.Bus.DroppedVramDataWriteOutsideVBlankCount;

/* Restart against the same save root: a fresh runner, a fresh host store
   object and hostile RAM again, so only the file can carry the state. */
var restart = SparkExternalRunner.Create(File.ReadAllBytes(spk), new SparkHostFileSaveStore(saveRoot));
if (!restart.IsSuccess)
{
    Expect("restart cartridge load", false, "the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
runner = restart.Runner!;
FillLowRamWithGarbage(runner);
lastDropped = 0;

Until(() => B("_g_bb_done") == 1);
Expect("restart boot checks done", B("_g_bb_done") == 1, $"g_bb_done={B("_g_bb_done")} at frame {frames}");
Until(() => B("_g_bb_menu_open") == 1);
Expect("restart opens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Expect("saved run survives restart", W("_g_bb_stage") >= 2 && W("_g_bb_owned_total") == 1,
    $"stage={W("_g_bb_stage")} owned={W("_g_bb_owned_total")} (want stage >=2, owned 1)");
Expect("options survive restart", B("_sound_enabled") == 0,
    $"sound_enabled={B("_sound_enabled")} volume={B("_sound_volume")} flashes={B("_flash_on")}");
Expect("restart save read succeeded", (B("_g_bb_saveio_read_status") & 0x01) != 0 &&
    W("_g_bb_saveio_payload_length") == PayloadSize,
    $"read=0x{B("_g_bb_saveio_read_status"):X2} query=0x{B("_g_bb_saveio_query_status"):X2} len={W("_g_bb_saveio_payload_length")}");

Press(SparkControllerButtons.B);
Expect("post-restart close writes again", B("_g_bb_saveio_write_count") >= 1 && SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

/* RESET GAME erases the game part of the payload but not the options:
   after another restart the run is new while sound stays off. */
Press(SparkControllerButtons.Start);
Expect("Start reopens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Press(SparkControllerButtons.Left);
Press(SparkControllerButtons.Left);
Expect("LEFT x2 reaches OPTIONS again", B("_g_bb_menu_page") == 3, $"page={B("_g_bb_menu_page")} (want 3)");
Press(SparkControllerButtons.Down);
Press(SparkControllerButtons.Down);
Press(SparkControllerButtons.Down);
Press(SparkControllerButtons.A);
Press(SparkControllerButtons.A);
Step(10);
Expect("RESET GAME starts a new run", W("_g_bb_stage") == 1 && B("_g_bb_menu_page") == 5,
    $"stage={W("_g_bb_stage")} page={B("_g_bb_menu_page")} (want 1/5)");
Expect("reset writes a new-game save", B("_g_bb_saveio_write_count") >= 3 && SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

var secondBootDropped = runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
var resetRestart = SparkExternalRunner.Create(File.ReadAllBytes(spk), new SparkHostFileSaveStore(saveRoot));
if (!resetRestart.IsSuccess)
{
    Expect("post-reset cartridge load", false, "the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
runner = resetRestart.Runner!;
FillLowRamWithGarbage(runner);
lastDropped = 0;

Until(() => B("_g_bb_menu_open") == 1);
Expect("post-reset boot opens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Expect("reset game stays reset", W("_g_bb_stage") == 1 && W("_g_bb_owned_total") == 1,
    $"stage={W("_g_bb_stage")} owned={W("_g_bb_owned_total")} (want 1/1)");
Expect("reset keeps options", B("_sound_enabled") == 0,
    $"sound_enabled={B("_sound_enabled")} volume={B("_sound_volume")} flashes={B("_flash_on")}");

var totalDropped = firstBootDropped + secondBootDropped + runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
Expect("no dropped VRAM writes", totalDropped == 0, $"{totalDropped} dropped");
Console.WriteLine(failures == 0
    ? $"RESULT: OK ({frames} frames, {firstBootWriteCount} first-boot save writes, save root restart/reset test complete)"
    : $"RESULT: FAILED, {failures} check(s)");
var result = failures == 0 ? 0 : 1;
CleanupSaveRoot();
return result;

void FillLowRamWithGarbage(SparkExternalRunner target)
{
    for (int a = 0x0200; a <= 0x1FFF; a++) target.Bus.Write((ushort)a, Garbage);
}

void CleanupSaveRoot()
{
    try
    {
        if (Directory.Exists(saveRoot)) Directory.Delete(saveRoot, recursive: true);
    }
    catch (IOException)
    {
    }
    catch (UnauthorizedAccessException)
    {
    }
}

static string FindRepoRoot()
{
    /* The checkout root: the first directory up with a .git entry (the
       Spark build has its own Makefile deeper down, so Makefile is not a
       reliable marker). */
    var dir = new DirectoryInfo(AppContext.BaseDirectory);
    while (dir is not null && !Directory.Exists(Path.Combine(dir.FullName, ".git"))
           && !File.Exists(Path.Combine(dir.FullName, ".git")))
        dir = dir.Parent;
    return dir?.FullName ?? Directory.GetCurrentDirectory();
}
