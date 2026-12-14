"""test_recorder.py - the evidence recorder writes the final incident report.

    python3 tests/test_recorder.py        (no network, no QNX needed)
"""
import json
import os
import pathlib
import sys
import tempfile
import types

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "src" / "qnx"))
import hg_recorder  # noqa: E402

WHY = ["boxed in at the gate", "balaclavas", "weapon seen", "panic button", "wrong fingerprint"]
EVIDENCE = {"outside_people": 2, "outside_faces": 2, "masked": 2, "armed": 1, "cabin_faces": 16,
            "audio_s": 29, "plate": "BX45YZGP", "car_colour": "silver", "clothing": "grey hoodie"}


def hijack(rec):
    rec.handle({"t": 0, "ev": "hello", "platform": "QNX OS 8.0"})
    rec.handle({"t": 15.6, "ev": "alert", "kind": "PRE_ALERT", "sev": "warn", "raised": 15.6,
                "text": "Possible hijacking in progress at this location.",
                "to": ["contacts", "tracker", "insurer", "police"], "why": WHY[:3]})
    rec.handle({"t": 26.0, "ev": "mode", "from": "CHECK_TOUCH", "to": "SUSPECT", "reason": "UNKNOWN_THUMB"})
    rec.handle({"t": 26.0, "ev": "alert", "kind": "HIJACK_CONFIRMED", "sev": "critical", "raised": 26.0,
                "text": "This vehicle is hijacked.", "to": ["contacts", "tracker", "insurer", "police"],
                "why": WHY, "evidence": EVIDENCE})
    rec.handle({"t": 54.25, "ev": "mode", "from": "SAFE_STOP", "to": "IMMOBILISED", "reason": "STOPPED"})
    rec.handle({"t": 54.25, "ev": "alert", "kind": "INCIDENT_REPORT", "sev": "info", "raised": 54.25,
                "text": "Full incident report.", "to": ["owner_app", "tracker", "insurer"],
                "channels": ["WhatsApp", "email"], "why": WHY, "evidence": EVIDENCE,
                "lat": -26.2375, "lon": 27.9094})


def test_incident_report_is_written_and_signed():
    with tempfile.TemporaryDirectory() as d:
        rec = hg_recorder.Recorder(types.SimpleNamespace(data=d, port=0, gateway="127.0.0.1:1"))
        hijack(rec)
        reports = sorted(pathlib.Path(d, "reports").glob("incident-*.json"))
        assert len(reports) == 1, reports
        r = json.loads(reports[0].read_text())
        assert r["why"] == WHY
        assert r["sent_to"] == ["owner_app", "tracker", "insurer"]
        assert r["channels"] == ["WhatsApp", "email"]
        assert r["evidence"]["plate"] == "BX45YZGP"
        kinds = [a["kind"] for a in r["alerts"]]
        assert kinds == ["PRE_ALERT", "HIJACK_CONFIRMED", "INCIDENT_REPORT"], kinds
        assert any("SUSPECT" in t["what"] for t in r["timeline"])
        # The report itself is sealed with the car's key.
        body = {k: v for k, v in r.items() if k != "sig"}
        assert r["sig"] == hg_recorder.sign(rec.key, hg_recorder.canonical(body))
        # And a message Thandi can read on her phone.
        msg = reports[0].with_suffix(".txt").read_text()
        assert "weapon seen" in msg and "BX45YZGP" in msg and "police" in msg.lower()


def test_signed_alerts_keep_the_why():
    with tempfile.TemporaryDirectory() as d:
        rec = hg_recorder.Recorder(types.SimpleNamespace(data=d, port=0, gateway="127.0.0.1:1"))
        hijack(rec)
        payload = rec.store.db.execute(
            "SELECT payload FROM alerts WHERE kind='HIJACK_CONFIRMED'").fetchone()[0]
        assert json.loads(payload)["why"] == WHY
        assert hg_recorder.verify(d) == 0


if __name__ == "__main__":
    failed = 0
    for name, fn in sorted(globals().items()):
        if name.startswith("test_"):
            try:
                fn()
                print(f"PASS  {name}")
            except AssertionError as e:
                failed += 1
                print(f"FAIL  {name}: {e!r}")
    sys.exit(1 if failed else 0)
