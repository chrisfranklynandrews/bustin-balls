/*
 * Headless check for the Spark build: runs dist/bustin-balls-spark.spk in
 * the emulator core, with hostile power-on RAM (every low-RAM byte 0xA5,
 * so uninitialised-static bugs cannot hide behind emulator zeroing),
 * reads the game's published globals through the .noi symbols, scripts a
 * pad sequence (menu, run shop buy/sell, page navigation, options), then
 * restarts the cartridge against the same file-backed save root and fails
 * unless the run and options come back.
 *
 * It also covers the timed autosave, a crafted stage-25 save taken through
 * the real prestige/menu path for a between-runs restore, an injected write
 * failure and retry, an injected read failure and boot retry, and a
 * permanently unreadable boot save (which must not be overwritten).
 *
 * Usage (after `make spark` in src/spark):
 *   dotnet run --project src/spark/tools/headless-check [-- <frames>]
 * Needs dotnet and the franklyn-spark sibling checkout (Spark.Core).
 */
using Spark.Core;

const byte Garbage = 0xA5;
const ushort CoreSaveSlotSize = 768; /* SAVE_SLOT_SIZE in src/core/save.h */
const ushort OptionsBlockSize = 5;
const ushort PayloadSize = CoreSaveSlotSize + OptionsBlockSize;
const byte SaveStatusSuccessBit = 0x01;

/* Save-layout offsets in the 768-byte core slot, from src/core/save.c.
   The crafted stage-25 save uses them; every crafted write rewrites the
   Fletcher checksum, so a layout mistake fails loudly rather than passing
   by accident. */
const int SaveMetaPpOffset = 10;
const int SaveMetaBulkLevelOffset = 27;
const int SaveMetaStarsOffset = 28;
const int SaveMetaPrestigesOffset = 33;
const int SaveMetaBulkPriceOffset = 67;
const int SaveMetaStarMult0Offset = 79;
const int SaveFlagsOffset = 133;
const int SaveRunStageOffset = 136;
const int SaveRunCashOffset = 138;
const int SaveCachePpGainOffset = 212;
const int SaveChecksumOffset = 766;
const byte SaveBetweenRunsFlag = 0x01;

var root = FindRepoRoot();
var spk = Path.Combine(root, "src/spark/dist/bustin-balls-spark.spk");
var noi = Path.Combine(root, "src/spark/dist/bustin-balls-spark.noi");
var maxFrames = 30000;
if (args.Length > 0 && (!int.TryParse(args[0], out maxFrames) || maxFrames <= 0))
{
    Console.WriteLine($"FAIL: frame count '{args[0]}' is not a positive integer");
    return 1;
}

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

RecordingSaveStore NewFileStore() => new(new SparkHostFileSaveStore(saveRoot));
var store = NewFileStore();
var creation = SparkExternalRunner.Create(File.ReadAllBytes(spk), store);
if (!creation.IsSuccess)
{
    Console.WriteLine("FAIL: the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
var runner = creation.Runner!;
FillLowRamWithGarbage(runner);

ushort Addr(string n)
{
    if (!symbols.TryGetValue(n, out var addr))
    {
        Console.WriteLine($"FAIL missing .noi symbol: {n}");
        CleanupSaveRoot();
        Environment.Exit(1);
    }
    return addr;
}
byte B(string n) => runner.Bus.Read(Addr(n));
ushort W(string n)
{
    var a = Addr(n);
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
ulong droppedEarlier = 0;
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

/* Hold a button only until its effect is visible. Unlike the fixed-length
   Press helper, this does not consume the rest of a short shake after the
   press has been recognised. */
bool TapUntil(SparkControllerButtons btn, Func<bool> condition, int maxFrames = 8)
{
    runner.SetPendingControllerButtons(0, btn);
    for (var frame = 0; frame < maxFrames; frame++)
    {
        Step();
        if (!condition()) continue;
        runner.SetPendingControllerButtons(0, SparkControllerButtons.None);
        return true;
    }
    runner.SetPendingControllerButtons(0, SparkControllerButtons.None);
    return false;
}
void SwitchRunner(SparkExternalRunner next)
{
    droppedEarlier += runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
    runner = next;
    FillLowRamWithGarbage(runner);
    lastDropped = 0;
}

/* Open the menu with START while a shake is still meant to be active. The
   first frame is evidence enough because the caller has just observed a
   non-zero offset; after that, a non-zero offset must remain visible while
   the press is waiting to be recognised. */
(bool Opened, bool ActiveEvidence, int Frames) OpenMenuDuringShake()
{
    runner.SetPendingControllerButtons(0, SparkControllerButtons.Start);
    var seenActive = false;
    for (var frame = 1; frame <= 8; frame++)
    {
        Step();
        var layers = ShakeLayers();
        if ((layers.Main.ScrollX != 0 || layers.Main.ScrollY != 0) && B("_g_bb_menu_open") == 0)
            seenActive = true;
        if (B("_g_bb_menu_open") == 1)
        {
            runner.SetPendingControllerButtons(0, SparkControllerButtons.None);
            return (true, frame == 1 || seenActive, frame);
        }
    }
    runner.SetPendingControllerButtons(0, SparkControllerButtons.None);
    return (false, false, 8);
}

bool SaveWriteOk()
{
    return B("_g_bb_saveio_write_failures") == 0 &&
           (B("_g_bb_saveio_write_status") & SaveStatusSuccessBit) != 0 &&
           W("_g_bb_saveio_payload_length") == PayloadSize;
}
bool LatestWriteOk()
{
    return (B("_g_bb_saveio_write_status") & SaveStatusSuccessBit) != 0 &&
           W("_g_bb_saveio_payload_length") == PayloadSize;
}

(FlourishTileLayerState Main, FlourishTileLayerState Foreground) ShakeLayers()
{
    return (runner.Scene.GetTileLayerState(FlourishTileLayerId.Layer1Main),
            runner.Scene.GetTileLayerState(FlourishTileLayerId.Layer0Foreground));
}

bool PollShakeStarted()
{
    for (var attempt = 0; attempt < 4; attempt++)
    {
        var layers = ShakeLayers();
        if (layers.Main.ScrollX != 0 || layers.Main.ScrollY != 0) return true;
        if (attempt + 1 < 4) Step();
    }
    return false;
}

/* Scroll is the opposite sign of the pixel shake modulo 512. The tables only
   use +-3 px, so values below 256 are negative shakes and values near 512 are
   positive shakes. */
int ShakeOffsetFromScroll(ushort scroll)
{
    if (scroll == 0) return 0;
    return scroll < 256 ? -(int)scroll : 512 - (int)scroll;
}

bool TryFindBallZeroSprite(out int originX, out int originY, out string detail)
{
    for (var y = 0; y < SparkCapturedFrame.VisibleHeight; y++)
    {
        for (var x = 0; x < SparkCapturedFrame.VisibleWidth; x++)
        {
            if (!runner.TryComposePixel(x, y, out var pixel) ||
                pixel.SourceKind != FlourishComposedPixelSourceKind.SpriteBand0 ||
                pixel.SpriteSample is not { } sample ||
                sample.SpriteIndex != 0)
                continue;

            originX = x - sample.LocalX;
            originY = y - sample.LocalY;
            detail = $"sample=({x},{y}) local=({sample.LocalX},{sample.LocalY}) origin=({originX},{originY})";
            return true;
        }
    }

    originX = 0;
    originY = 0;
    detail = "no visible sprite-0 pixel";
    return false;
}

/* Follow one stage shake without assuming the frame on which its first write
   lands. The ball position captured before each Step is the position the
   sprite upload during that Step uses: VRAM drawing precedes the frame's
   simulation, and the diagnostic updates after the simulation. */
(bool Started, bool Centered, bool ForegroundOk, bool AmplitudesOk, bool SpriteOk, string Detail) ObserveStageShake()
{
    const int BaseSpriteX = 28; /* GFX_FIELD_X * 8 - 4 */
    const int BaseSpriteY = 20; /* GFX_FIELD_Y * 8 - 4 */
    var started = false;
    var centered = false;
    var foregroundOk = true;
    var amplitudesOk = true;
    var spriteOk = true;
    var startFrame = -1;
    var centerFrame = -1;
    var firstOffset = "none";
    var spriteDetail = "not checked";

    for (var frame = 0; frame < 24; frame++)
    {
        var ballX = W("_g_bb_ball0_x");
        var ballY = W("_g_bb_ball0_y");
        Step();

        var layers = ShakeLayers();
        var shakeX = ShakeOffsetFromScroll(layers.Main.ScrollX);
        var shakeY = ShakeOffsetFromScroll(layers.Main.ScrollY);
        if (layers.Foreground.ScrollX != 0 || layers.Foreground.ScrollY != 0) foregroundOk = false;
        if (Math.Abs(shakeX) > 3 || Math.Abs(shakeY) > 3) amplitudesOk = false;

        if (!started)
        {
            if (shakeX == 0 && shakeY == 0) continue;
            started = true;
            startFrame = frame;
            firstOffset = $"({shakeX},{shakeY}) scroll=({layers.Main.ScrollX},{layers.Main.ScrollY})";

            if (!TryFindBallZeroSprite(out var originX, out var originY, out spriteDetail))
            {
                spriteOk = false;
            }
            else
            {
                var expectedX = BaseSpriteX + (ballX >> 5) + shakeX;
                var expectedY = BaseSpriteY + (ballY >> 5) + shakeY;
                spriteOk = originX == expectedX && originY == expectedY;
                spriteDetail += $" expected=({expectedX},{expectedY}) ballUnits=({ballX},{ballY}) shake=({shakeX},{shakeY})";
            }
            continue;
        }

        if (shakeX == 0 && shakeY == 0)
        {
            centered = true;
            centerFrame = frame;
            break;
        }
    }

    return (started, centered, foregroundOk, amplitudesOk, spriteOk,
        $"startFrame={startFrame} centerFrame={centerFrame} first={firstOffset} sprite: {spriteDetail}");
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
Press(SparkControllerButtons.Select);
Expect("SELECT closes the menu", B("_g_bb_menu_open") == 0, $"open={B("_g_bb_menu_open")}");
Expect("first menu close writes a save", B("_g_bb_saveio_write_count") >= 1 && SaveWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");
Press(SparkControllerButtons.Select);
Expect("SELECT reopens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")}");
Press(SparkControllerButtons.B);
Expect("B closes the menu", B("_g_bb_menu_open") == 0, $"open={B("_g_bb_menu_open")}");

var writesAfterBootMenuClose = B("_g_bb_saveio_write_count");
Until(() => W("_g_bb_stage") >= 2);

Expect("stage 1 clears", W("_g_bb_stage") >= 2, $"stage={W("_g_bb_stage")} at frame {frames}");
Expect("timed autosave writes at stage clear", B("_g_bb_saveio_write_count") == writesAfterBootMenuClose + 1,
    $"writes {writesAfterBootMenuClose} -> {B("_g_bb_saveio_write_count")}");

var layers = ShakeLayers();
Expect("main layer wraps for screen shake", layers.Main.WrapX && layers.Main.WrapY,
    $"wrapX={layers.Main.WrapX} wrapY={layers.Main.WrapY} control=0x{layers.Main.ControlByte:X2}");
var stageShake = ObserveStageShake();
Expect("stage-clear shake stays bounded on only the main layer",
    stageShake.Started && stageShake.Centered && stageShake.ForegroundOk && stageShake.AmplitudesOk,
    stageShake.Detail);
Expect("ball sprite origin tracks the layer shake", stageShake.SpriteOk, stageShake.Detail);
Expect("one free ball", W("_g_bb_owned_total") == 1, $"owned={W("_g_bb_owned_total")}");

Press(SparkControllerButtons.R);
Expect("R selects the next ball type", B("_g_bb_panel_type") == 1, $"type={B("_g_bb_panel_type")} (want 1)");
Press(SparkControllerButtons.L);
Expect("L selects the previous ball type", B("_g_bb_panel_type") == 0, $"type={B("_g_bb_panel_type")} (want 0)");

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
var writesBeforeOptions = B("_g_bb_saveio_write_count");
Press(SparkControllerButtons.Down);
Press(SparkControllerButtons.A);
Press(SparkControllerButtons.Down);
Press(SparkControllerButtons.A);
Press(SparkControllerButtons.Up);
Press(SparkControllerButtons.Up);
Press(SparkControllerButtons.A);
Step(10);
Expect("volume, flashes and sound change", B("_sound_volume") == 0 && B("_flash_on") == 0 && B("_sound_enabled") == 0,
    $"sound_enabled={B("_sound_enabled")} volume={B("_sound_volume")} flashes={B("_flash_on")}");
Expect("all options writes succeed", B("_g_bb_saveio_write_count") == writesBeforeOptions + 3 && SaveWriteOk(),
    $"writes {writesBeforeOptions} -> {B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

var writesBeforeFailedClose = B("_g_bb_saveio_write_count");
runner.Bus.ArmSaveFailure(read: false);
Press(SparkControllerButtons.B);
Expect("injected close write fails without being lost", B("_g_bb_menu_open") == 0 &&
    B("_g_bb_saveio_write_failures") == 1 && B("_g_bb_saveio_write_dirty") == 1 &&
    B("_g_bb_saveio_write_count") == writesBeforeFailedClose,
    $"writes={B("_g_bb_saveio_write_count")} failures={B("_g_bb_saveio_write_failures")} dirty={B("_g_bb_saveio_write_dirty")}");
Step(80);
Expect("failed write retries on a spare frame", B("_g_bb_saveio_write_dirty") == 0 &&
    B("_g_bb_saveio_write_count") == writesBeforeFailedClose + 1 && LatestWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} failures={B("_g_bb_saveio_write_failures")} dirty={B("_g_bb_saveio_write_dirty")}");

var firstBootWriteCount = B("_g_bb_saveio_write_count");

/* Restart against the same save root: a fresh runner, a fresh host store
   object and hostile RAM again, so only the file can carry the state. */
var store2 = NewFileStore();
var restart = SparkExternalRunner.Create(File.ReadAllBytes(spk), store2);
if (!restart.IsSuccess)
{
    Expect("restart cartridge load", false, "the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
SwitchRunner(restart.Runner!);

Until(() => B("_g_bb_done") == 1);
Expect("restart boot checks done", B("_g_bb_done") == 1, $"g_bb_done={B("_g_bb_done")} at frame {frames}");
Until(() => B("_g_bb_menu_open") == 1);
Expect("restart opens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Expect("saved run survives restart", W("_g_bb_stage") >= 2 && W("_g_bb_owned_total") == 1,
    $"stage={W("_g_bb_stage")} owned={W("_g_bb_owned_total")} (want stage >=2, owned 1)");
Expect("options survive restart", B("_sound_enabled") == 0 && B("_sound_volume") == 0 && B("_flash_on") == 0,
    $"sound_enabled={B("_sound_enabled")} volume={B("_sound_volume")} flashes={B("_flash_on")}");
Expect("restart save read succeeded", (B("_g_bb_saveio_read_status") & SaveStatusSuccessBit) != 0 &&
    W("_g_bb_saveio_payload_length") == PayloadSize && B("_g_bb_saveio_unreadable") == 0,
    $"read=0x{B("_g_bb_saveio_read_status"):X2} query=0x{B("_g_bb_saveio_query_status"):X2} len={W("_g_bb_saveio_payload_length")}");

Press(SparkControllerButtons.B);
Expect("post-restart close writes again", B("_g_bb_saveio_write_count") >= 1 && LatestWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");
var savedRunPayload = store2.LastPayload is null ? Array.Empty<byte>() : store2.LastPayload.ToArray();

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
Expect("reset writes a new-game save", B("_g_bb_saveio_write_count") >= 3 && LatestWriteOk(),
    $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

var resetRestartStore = NewFileStore();
var resetRestart = SparkExternalRunner.Create(File.ReadAllBytes(spk), resetRestartStore);
if (!resetRestart.IsSuccess)
{
    Expect("post-reset cartridge load", false, "the cartridge did not load");
    CleanupSaveRoot();
    return 1;
}
SwitchRunner(resetRestart.Runner!);

Until(() => B("_g_bb_menu_open") == 1);
Expect("post-reset boot opens the menu", B("_g_bb_menu_open") == 1, $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")}");
Expect("reset game stays reset", W("_g_bb_stage") == 1 && W("_g_bb_owned_total") == 1,
    $"stage={W("_g_bb_stage")} owned={W("_g_bb_owned_total")} (want 1/1)");
Expect("reset keeps options", B("_sound_enabled") == 0 && B("_sound_volume") == 0 && B("_flash_on") == 0,
    $"sound_enabled={B("_sound_enabled")} volume={B("_sound_volume")} flashes={B("_flash_on")}");

/* Between-runs restore: use the real stage-2 save as a valid template,
   craft only the fields needed to make it a stage-25 run with two PP and
   two Basic stars, then go through the real PRESTIGE menu path. The boot
   read also has one injected failure, proving the boot read retry. */
var identity = runner.SaveIdentity;
var layoutOk = savedRunPayload.Length == PayloadSize &&
               savedRunPayload[SaveFlagsOffset] == 0 &&
               Read16(savedRunPayload, SaveRunStageOffset) == 2;
Expect("captured save has the expected layout", layoutOk,
    $"len={savedRunPayload.Length} flags={Read8(savedRunPayload, SaveFlagsOffset)} stage={Read16(savedRunPayload, SaveRunStageOffset)}");

if (layoutOk)
{
    var crafted = CraftStage25Payload(savedRunPayload);
    var craftedStore = new SparkInMemorySaveStore(new Dictionary<SparkSaveIdentity, byte[]> { [identity] = crafted });
    var craftedCreate = SparkExternalRunner.Create(File.ReadAllBytes(spk), craftedStore);
    if (!craftedCreate.IsSuccess)
    {
        Expect("crafted cartridge load", false, "the cartridge did not load");
    }
    else
    {
        SwitchRunner(craftedCreate.Runner!);
        runner.Bus.ArmSaveFailure(read: true);
        Until(() => B("_g_bb_menu_open") == 1);
        Expect("injected boot read failure is retried", B("_g_bb_saveio_unreadable") == 0 &&
            (B("_g_bb_saveio_read_status") & SaveStatusSuccessBit) != 0 && W("_g_bb_stage") == 25,
            $"unreadable={B("_g_bb_saveio_unreadable")} read=0x{B("_g_bb_saveio_read_status"):X2} stage={W("_g_bb_stage")}");
        Expect("crafted stars and PP load", B("_g_bb_meta_stars") == 2 && W("_g_bb_meta_pp") == 2,
            $"stars={B("_g_bb_meta_stars")} pp={W("_g_bb_meta_pp")}");

        Press(SparkControllerButtons.B);
        Expect("crafted run menu closes", B("_g_bb_menu_open") == 0, $"open={B("_g_bb_menu_open")}");
        Press(SparkControllerButtons.X);
        var bulkBuyStarted = TapUntil(SparkControllerButtons.A, () => B("_g_bb_panel_pending") != 0);
        Press(SparkControllerButtons.L | SparkControllerButtons.R);
        Expect("opposing type chord keeps a bulk buy queued", bulkBuyStarted && B("_g_bb_panel_pending") != 0,
            $"started={bulkBuyStarted} pending={B("_g_bb_panel_pending")} bulk={B("_g_bb_panel_bulk")}");
        Step(8);
        Press(SparkControllerButtons.X);
        Press(SparkControllerButtons.Start);
        Expect("menu reopens after the bulk chord check", B("_g_bb_menu_open") == 1,
            $"open={B("_g_bb_menu_open")} page={B("_g_bb_menu_page")} bulk={B("_g_bb_panel_bulk")}");

        Press(SparkControllerButtons.Right);
        Expect("RIGHT reaches PRESTIGE", B("_g_bb_menu_page") == 0, $"page={B("_g_bb_menu_page")} (want 0)");
        Press(SparkControllerButtons.A);
        Press(SparkControllerButtons.A);
        Step(10);
        Expect("prestige enters the between-runs shop", B("_g_bb_menu_between") == 1 && B("_g_bb_menu_page") == 1,
            $"between={B("_g_bb_menu_between")} page={B("_g_bb_menu_page")} (want 1/1)");
        Expect("prestige banks PP and keeps stars", W("_g_bb_meta_pp") == 3 &&
            W("_g_bb_meta_prestiges") == 1 && B("_g_bb_meta_stars") == 2,
            $"pp={W("_g_bb_meta_pp")} prestiges={W("_g_bb_meta_prestiges")} stars={B("_g_bb_meta_stars")}");
        Expect("between-runs write succeeds", LatestWriteOk(),
            $"writes={B("_g_bb_saveio_write_count")} status=0x{B("_g_bb_saveio_write_status"):X2} len={W("_g_bb_saveio_payload_length")}");

        var betweenPayload = ReadPayload(craftedStore, identity);
        Expect("stored payload is between runs with progress", betweenPayload.Length == PayloadSize &&
            Read8(betweenPayload, SaveFlagsOffset) == SaveBetweenRunsFlag &&
            Read16(betweenPayload, SaveMetaPrestigesOffset) == 1 &&
            Read8(betweenPayload, SaveMetaStarsOffset) == 2 &&
            BigNumWhole(betweenPayload, SaveMetaPpOffset) == 3,
            $"len={betweenPayload.Length} flags={Read8(betweenPayload, SaveFlagsOffset)} prestiges={Read16(betweenPayload, SaveMetaPrestigesOffset)} stars={Read8(betweenPayload, SaveMetaStarsOffset)} pp={BigNumWhole(betweenPayload, SaveMetaPpOffset)}");

        var betweenRestartStore = new SparkInMemorySaveStore(new Dictionary<SparkSaveIdentity, byte[]> { [identity] = betweenPayload });
        var betweenRestart = SparkExternalRunner.Create(File.ReadAllBytes(spk), betweenRestartStore);
        if (!betweenRestart.IsSuccess)
        {
            Expect("between-runs restart load", false, "the cartridge did not load");
        }
        else
        {
            SwitchRunner(betweenRestart.Runner!);
            Until(() => B("_g_bb_menu_open") == 1);
            Expect("between-runs state survives restart", B("_g_bb_menu_between") == 1 &&
                W("_g_bb_meta_pp") == 3 && W("_g_bb_meta_prestiges") == 1 && B("_g_bb_meta_stars") == 2,
                $"between={B("_g_bb_menu_between")} pp={W("_g_bb_meta_pp")} prestiges={W("_g_bb_meta_prestiges")} stars={B("_g_bb_meta_stars")}");

            Expect("between-runs restart boots with flashes off", B("_flash_on") == 0,
                $"flash={B("_flash_on")} page={B("_g_bb_menu_page")} between={B("_g_bb_menu_between")}");
            Press(SparkControllerButtons.Left);
            Press(SparkControllerButtons.Left);
            Expect("LEFT x2 reaches OPTIONS for flash toggle", B("_g_bb_menu_page") == 3,
                $"page={B("_g_bb_menu_page")} (want 3)");
            Press(SparkControllerButtons.Down);
            Press(SparkControllerButtons.Down);
            Press(SparkControllerButtons.A);
            Expect("FLASH & SHAKE turns back on", B("_flash_on") == 1,
                $"flash={B("_flash_on")} page={B("_g_bb_menu_page")}");
            var runClosed = TapUntil(SparkControllerButtons.B, () => B("_g_bb_menu_open") == 0);
            var postRunShakeStarted = PollShakeStarted();
            layers = ShakeLayers();
            var preMenuShakeX = ShakeOffsetFromScroll(layers.Main.ScrollX);
            var preMenuShakeY = ShakeOffsetFromScroll(layers.Main.ScrollY);
            Expect("post-prestige shake starts on only the main layer",
                runClosed && postRunShakeStarted && (preMenuShakeX != 0 || preMenuShakeY != 0) &&
                layers.Foreground.ScrollX == 0 && layers.Foreground.ScrollY == 0,
                $"closed={runClosed} started={postRunShakeStarted} shake=({preMenuShakeX},{preMenuShakeY}) main=({layers.Main.ScrollX},{layers.Main.ScrollY}) foreground=({layers.Foreground.ScrollX},{layers.Foreground.ScrollY}) open={B("_g_bb_menu_open")} flash={B("_flash_on")}");
            var suppressionOpen = OpenMenuDuringShake();
            Step(2);
            layers = ShakeLayers();
            Expect("open menu suppresses an active screen shake",
                suppressionOpen.Opened && suppressionOpen.ActiveEvidence &&
                layers.Main.ScrollX == 0 && layers.Main.ScrollY == 0 && B("_g_bb_menu_open") == 1,
                $"opened={suppressionOpen.Opened} active={suppressionOpen.ActiveEvidence} openFrames={suppressionOpen.Frames} preMenuShake=({preMenuShakeX},{preMenuShakeY}) main=({layers.Main.ScrollX},{layers.Main.ScrollY}) open={B("_g_bb_menu_open")}");
            var menuClosed = TapUntil(SparkControllerButtons.B, () => B("_g_bb_menu_open") == 0);
            Expect("B closes the menu after shake suppression", menuClosed && B("_g_bb_menu_open") == 0,
                $"closed={menuClosed} open={B("_g_bb_menu_open")}");
            Press(SparkControllerButtons.X);
            Expect("X cycles the bulk amount", B("_g_bb_panel_bulk") == 1,
                $"bulk={B("_g_bb_panel_bulk")} (want 1)");
            Press(SparkControllerButtons.B);
            Expect("B still cycles the bulk amount", B("_g_bb_panel_bulk") == 0,
                $"bulk={B("_g_bb_panel_bulk")} (want 0)");
        }
    }
}

/* A permanently unreadable boot save must never be overwritten: closing
   the menu issues no write command at all while the unreadable flag is set. */
var unreadableInner = new SparkInMemorySaveStore(new Dictionary<SparkSaveIdentity, byte[]> { [identity] = savedRunPayload });
var unreadableStore = new FailingReadStore(unreadableInner);
var unreadableCreate = SparkExternalRunner.Create(File.ReadAllBytes(spk), unreadableStore);
if (!unreadableCreate.IsSuccess)
{
    Expect("unreadable-save cartridge load", false, "the cartridge did not load");
}
else
{
    SwitchRunner(unreadableCreate.Runner!);
    Until(() => B("_g_bb_menu_open") == 1);
    Expect("unreadable boot save is marked", B("_g_bb_saveio_unreadable") == 1,
        $"unreadable={B("_g_bb_saveio_unreadable")} query=0x{B("_g_bb_saveio_query_status"):X2}");
    Press(SparkControllerButtons.B);
    Step(10);
    Expect("unreadable save is not overwritten", B("_g_bb_saveio_write_count") == 0 && unreadableStore.Writes == 0,
        $"write_count={B("_g_bb_saveio_write_count")} store_writes={unreadableStore.Writes}");
}

var totalDropped = droppedEarlier + runner.Bus.DroppedVramDataWriteOutsideVBlankCount;
Expect("no dropped VRAM writes", totalDropped == 0, $"{totalDropped} dropped");
Console.WriteLine(failures == 0
    ? $"RESULT: OK ({frames} frames, {firstBootWriteCount} first-boot save writes, save root restart/reset/failure test complete)"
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

static byte Read8(byte[] payload, int offset)
{
    return payload.Length > offset ? payload[offset] : (byte)0;
}

static ushort Read16(byte[] payload, int offset)
{
    return (ushort)(Read8(payload, offset) | (Read8(payload, offset + 1) << 8));
}

static uint Read32(byte[] payload, int offset)
{
    return (uint)Read16(payload, offset) | ((uint)Read16(payload, offset + 2) << 16);
}

static void Write16(byte[] payload, int offset, ushort value)
{
    payload[offset] = (byte)value;
    payload[offset + 1] = (byte)(value >> 8);
}

static void Write32(byte[] payload, int offset, uint value)
{
    Write16(payload, offset, (ushort)value);
    Write16(payload, offset + 2, (ushort)(value >> 16));
}

static void WriteBigNumMantissa(byte[] payload, int offset, uint mantissa)
{
    Write32(payload, offset, mantissa);
    Write16(payload, offset + 4, 0);
}

static uint BigNumWhole(byte[] payload, int offset)
{
    return Read32(payload, offset) >> 16;
}

static void FixSaveChecksum(byte[] payload)
{
    byte s1 = 0;
    byte s2 = 0;
    for (var i = 0; i < SaveChecksumOffset; i++)
    {
        s1 = (byte)(s1 + payload[i]);
        s2 = (byte)(s2 + s1);
    }
    payload[SaveChecksumOffset] = s1;
    payload[SaveChecksumOffset + 1] = s2;
}

static byte[] CraftStage25Payload(byte[] source)
{
    var payload = source.ToArray();
    Write16(payload, SaveRunStageOffset, 25);
    WriteBigNumMantissa(payload, SaveCachePpGainOffset, 1u << 16);       /* 1.0 fixed point */
    WriteBigNumMantissa(payload, SaveMetaPpOffset, 2u << 16);            /* 2 PP before prestige */
    WriteBigNumMantissa(payload, SaveRunCashOffset, 10000u << 16);       /* bulk-buy test cash */
    payload[SaveMetaStarsOffset] = 2;                                    /* Basic stars */
    payload[SaveMetaBulkLevelOffset] = 1;                                /* x10 bulk buying */
    WriteBigNumMantissa(payload, SaveMetaBulkPriceOffset, 25u << 16);    /* level-1 bulk price */
    WriteBigNumMantissa(payload, SaveMetaStarMult0Offset, 147456u);      /* 1.5^2 fixed point */
    FixSaveChecksum(payload);
    return payload;
}

static byte[] ReadPayload(ISparkSaveStore store, SparkSaveIdentity identity)
{
    return store.Read(identity) is SparkSaveReadPresent present
        ? present.Payload.ToArray()
        : Array.Empty<byte>();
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

sealed class RecordingSaveStore : ISparkSaveStore
{
    private readonly ISparkSaveStore _inner;

    public RecordingSaveStore(ISparkSaveStore inner)
    {
        _inner = inner;
    }

    public byte[]? LastPayload { get; private set; }
    public int Writes { get; private set; }

    public SparkSaveReadResult Read(SparkSaveIdentity identity) => _inner.Read(identity);

    public SparkSaveWriteResult Write(SparkSaveIdentity identity, ReadOnlyMemory<byte> payload)
    {
        Writes++;
        var result = _inner.Write(identity, payload);
        if (result is SparkSaveWriteSuccess) LastPayload = payload.ToArray();
        return result;
    }
}

sealed class FailingReadStore : ISparkSaveStore
{
    private readonly ISparkSaveStore _inner;

    public FailingReadStore(ISparkSaveStore inner)
    {
        _inner = inner;
    }

    public int Writes { get; private set; }

    public SparkSaveReadResult Read(SparkSaveIdentity identity)
    {
        return new SparkSaveReadFailure("Injected permanent read failure for the headless check.");
    }

    public SparkSaveWriteResult Write(SparkSaveIdentity identity, ReadOnlyMemory<byte> payload)
    {
        Writes++;
        return _inner.Write(identity, payload);
    }
}
