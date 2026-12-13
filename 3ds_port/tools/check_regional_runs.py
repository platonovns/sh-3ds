"""Verify local Azahar reports against the exact game binary, without copying SD data."""
import hashlib
import json
from pathlib import Path

port = Path(__file__).resolve().parents[1]
rom = (port / "silenthill_game.3dsx").read_bytes()
sha = hashlib.sha256(rom).hexdigest()
writes, reloads = set(), set()
expected = {
    "disc1": "USA SLUS-00707 v1.0", "disc4": "USA SLUS-00707 v1.1",
    "disc2": "Japan SLPM-86192 v1.0", "disc3": "Japan SLPM-86192 v1.0",
    "disc5": "Japan SLPM-86192 v1.1 FIX", "disc6": "Japan SLPM-86192 v1.1",
    "disc8": "Japan SLPM-86192 v1.2", "jpn": "Japan SLPM-86192 v1.2",
    "pal": "PAL SLES-01514 v1.0",
}
scenes, options, loaded, cameras, languages = set(), set(), set(), set(), set()
for manifest in sorted((port / "build").glob("regional-azahar-*/runs/*/run.json")):
    run = manifest.parent
    profile = run.parent.parent.name.removeprefix("regional-azahar-")
    meta = json.loads(manifest.read_text("utf-8-sig"))
    if meta["build_sha256"].lower() != sha or not meta.get("build_identity"):
        continue
    for name in ("stage4_status", "options-status", "save-status", "resave-status", "reload-status"):
        path = run / (name + ".txt")
        if not path.exists():
            continue
        data = dict(line.split("=", 1) for line in path.read_text("utf-8-sig").splitlines() if "=" in line)
        if data.get("report_complete") != "1" or data.get("build") != meta["build_identity"]:
            continue
        assert data["first_failure"] == "0", (run, data.get("operation"))
        region = data["disc_version"].split(" ")[0]
        if name == "stage4_status" and meta["result"].startswith("MAP0_REPORT_READY"):
            assert data["disc_version"] == expected[profile] and data["memcard_ready"] == "1"
            assert int(data["title_frames"]) >= 60 and int(data["map_frames"]) >= 60
            assert data["game_state"] == "11" and data["map_idx"] == "0"
            scenes.add(profile)
            if (run / "camera.cfg").is_file() and int(data["map_frames"]) >= 300:
                cameras.add((region, int((run / "camera.cfg").read_text().splitlines()[1].split("=")[1])))
                if region == "PAL":
                    languages.add(int((run / "pal_language.cfg").read_text()))
        if name == "options-status" and data["game_state"] == "18" and data["game_step"] == "4":
            options.add(region)
        if name == "resave-status" and data["game_state"] == "16":
            if any(k.startswith("state_") and v.split(",")[3:5] == ["16", "3"]
                   for k, v in data.items()):
                writes.add(region)
        if name in ("save-status", "reload-status") and data["game_state"] == "11":
            assert (data["map_idx"], data["map_room"]) == ("3", "9")
            assert (data["player_x"], data["player_z"]) == ("251187", "575897")
            assert [data[f"inventory_slot_{i}"] for i in range(6)] == ["32,3","160,15","192,60","128,1","224,1","225,1"]
            (loaded if name == "save-status" else reloads).add(region)
print(sha, len(rom), sorted(scenes), sorted(options), sorted(loaded), sorted(cameras), sorted(languages))
assert scenes == set(expected)
assert options == writes == loaded == reloads == {"Japan", "USA", "PAL"}
assert cameras == {(region, mode) for region in options for mode in (1, 2, 3)}
assert languages == {1, 2, 3, 4}
