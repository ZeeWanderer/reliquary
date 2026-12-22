"""Negative controls for the offline compatibility review."""
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from review import API, METHODS, WATCH, classify

class TestEvidence(unittest.TestCase):
    def setUp(self):
        self.names = [f"UnrelatedMethod{i}" for i in range(28)]+sorted(WATCH)
        self.hits = {name: self.ref(name) for name in self.names}
        self.calls = {name: [("common",45)] for name in self.names}
        self.pad = METHODS["controller"][0]

    def ref(self, name):
        return [(API[:-3],10,"%r13"),(name,40,"%r8"),(name,90,"%rsi")]

    def states(self):
        return classify(self.names,self.hits,self.calls)[0]

    def test_reordered(self):
        self.names.reverse()
        self.assertEqual(set(self.states().values()),{"verified"})

    def test_duplicate(self):
        self.hits[self.names[0]]=self.ref(self.pad)
        self.assertEqual(self.states()[self.pad],"failed")
        self.assertEqual(self.states()[METHODS["mouse"][0]],"verified")

    def test_missing_group(self):
        self.hits[METHODS["group"][0]]=[]
        self.assertEqual(self.states()[METHODS["group"][0]],"unknown")

    def test_disagreement(self):
        self.hits[self.pad][-1]=("SomeOtherFunction",90,"%rsi")
        self.assertEqual(self.states()[self.pad],"failed")

    def test_wrong_interface(self):
        self.hits[self.pad][0]=("AnotherInterface",10,"%r13")
        self.assertEqual(self.states()[self.pad],"unknown")

    def test_unrelated_call(self):
        self.calls[self.pad]=[("unrelated",45)]
        self.assertEqual(self.states()[self.pad],"failed")

    def test_no_consensus(self):
        self.calls={name:[(name,45)] for name in self.names}
        self.assertFalse(self.states())
        self.assertNotIn("verified",self.states().values())

    def test_unnamed_cancel(self):
        self.hits[METHODS["cancel"][0]]=[]
        self.assertEqual(self.states()[METHODS["cancel"][0]],"unknown")

if __name__ == "__main__":
    unittest.main()
