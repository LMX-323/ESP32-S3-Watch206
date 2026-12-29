import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from relay import Status
from check_backup import verify


class HostTests(unittest.TestCase):
    def test_relay(self):
        r, w = "r"*32, "w"*32
        s = Status(r.encode(), w.encode())
        get = dict(op="get", token=r)
        push = dict(op="status", token=w, state="done", secret="private")
        self.assertEqual(s.request(get)["state"], "unknown")
        for msg in ({}, dict(push, token=r), dict(get, token=w), dict(push, op="approve"),
                    dict(push, remainingPct=101), dict(push, remainingPct=True)):
            self.assertIn("error", s.request(msg))
        self.assertTrue(s.request(push)["ok"])
        self.assertEqual(s.request(get), {"state":"done","remainingPct":None})
        s.updated -= 121
        self.assertEqual(s.request(get)["state"], "unknown")

    def test_backup(self):
        with TemporaryDirectory() as d:
            a, b = Path(d)/"a", Path(d)/"b"
            a.write_bytes(b"abc")
            b.write_bytes(b"abc")
            self.assertEqual(len(verify(a,b,3)),64)
            self.assertRaises(ValueError, verify,a,a,3)
            self.assertRaises(ValueError, verify,a,b,4)
            b.write_bytes(b"xyz")
            self.assertRaises(ValueError, verify,a,b,3)
            a.write_bytes(bytes(3))
            b.write_bytes(bytes(3))
            self.assertRaises(ValueError, verify,a,b,3)


if __name__ == "__main__":
    unittest.main()
