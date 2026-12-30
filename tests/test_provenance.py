import shutil, sys, tempfile, unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "firmware"))
from provenance import source_digest, source_files

REPO = Path(__file__).resolve().parents[1]
CHANGED_FILE = Path('firmware') / 'VERSION'


class SourceDigest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        for p in source_files(REPO):
            dest = self.tmp / p.relative_to(REPO)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, dest)

    def test_stable(self):
        self.assertEqual(source_digest(self.tmp), source_digest(self.tmp))

    def test_matches_real_checkout(self):
        self.assertEqual(source_digest(self.tmp), source_digest(REPO))

    def test_changes_with_firmware_file(self):
        before = source_digest(self.tmp)
        with open(self.tmp / CHANGED_FILE, 'ab') as f:
            f.write(b'x')
        self.assertNotEqual(before, source_digest(self.tmp))

    def test_ignores_pycache(self):
        before = source_digest(self.tmp)
        cache = self.tmp / 'firmware' / '__pycache__'
        cache.mkdir()
        (cache / 'build.cpython-312.pyc').write_bytes(b'junk')
        (self.tmp / 'card' / 'stray.pyc').write_bytes(b'junk')
        self.assertEqual(before, source_digest(self.tmp))

    def test_ignores_gitignored_build_output(self):
        before = source_digest(REPO)
        out = Path(tempfile.mkdtemp(prefix='out-test-', dir=REPO / 'firmware'))
        self.addCleanup(shutil.rmtree, out, ignore_errors=True)
        (out / 'main.bin').write_bytes(b'junk')
        self.assertEqual(before, source_digest(REPO))


class ModelSources(unittest.TestCase):
    shared = {'firmware/VERSION', 'firmware/build.py', 'firmware/oe_container.py', 'firmware/provenance.py'}
    ep1 = {'firmware/ep1.mjs', 'firmware/ep1_container.mjs', 'firmware/ep1_patch.mjs',
           'firmware/src/ep1/patches.json', 'firmware/src/ep1/sub/menu.s', 'spectra/src/data/camera-labels.json'}
    om3 = {'firmware/src/editor.s', 'card/mklabels.py', 'research/sunlit-foliage/make_tables.py'}

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.repo = Path(directory.name)
        for name in self.shared | self.ep1 | self.om3 | {'firmware/src/ep1/__pycache__/ignored.pyc'}:
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'original')

    def test_model_file_sets(self):
        def names(model):
            return {p.relative_to(self.repo).as_posix() for p in source_files(self.repo, model)}
        self.assertEqual(names('E068'), self.shared | self.ep1)
        self.assertEqual(names('E147'), self.shared | self.om3)
        self.assertEqual(source_digest(self.repo), source_digest(self.repo, 'E147'))
        with self.assertRaises(ValueError):
            source_digest(self.repo, 'unknown')

    def test_model_digest_isolation(self):
        for name in sorted(self.shared | self.ep1 | self.om3):
            with self.subTest(name=name):
                e068 = source_digest(self.repo, 'E068')
                e147 = source_digest(self.repo, 'E147')
                (self.repo / name).write_bytes(b'edit')
                self.assertEqual(e068 != source_digest(self.repo, 'E068'), name not in self.om3)
                self.assertEqual(e147 != source_digest(self.repo, 'E147'), name not in self.ep1)

    def test_ep1_checkout_matches_export(self):
        files = source_files(REPO, 'E068')
        self.assertTrue(any(p.suffix == '.s' for p in files))
        with tempfile.TemporaryDirectory() as tmp:
            for path in files:
                dest = Path(tmp) / path.relative_to(REPO)
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, dest)
            self.assertEqual(source_digest(tmp, 'E068'), source_digest(REPO, 'E068'))


if __name__ == '__main__':
    unittest.main()
