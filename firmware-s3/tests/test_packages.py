import hashlib,io,json,sys,unittest,zipfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from local_control import wasm_package
ROOT=Path(__file__).resolve().parents[2]
def package(files):
    buffer=io.BytesIO()
    with zipfile.ZipFile(buffer,'w') as archive:
        for name,data in files.items():archive.writestr(name,data)
    return buffer.getvalue()
class Packages(unittest.TestCase):
    def files(self):
        path=ROOT/'pc/builtin-clawpkgs/wasm-piano'
        return {name:(path/name).read_bytes() for name in ('hachiapp.json','runtime/widget.json','runtime/app.wasm')}
    def test_original_package_can_be_read_without_extraction(self):
        metadata,wasm=wasm_package(package(self.files()));self.assertEqual(metadata['id'],'wasm-piano');self.assertEqual(metadata['sha256'],hashlib.sha256(wasm).hexdigest())
    def test_path_traversal_is_rejected(self):
        files=self.files();files['../outside']=b'no'
        with self.assertRaises(ValueError):wasm_package(package(files))
    def test_checksum_mismatch_is_rejected(self):
        files=self.files();files['runtime/app.wasm']+=b'changed'
        with self.assertRaises(ValueError):wasm_package(package(files))
    def test_non_wasm_component_is_not_reported_as_supported(self):
        files=self.files();del files['runtime/app.wasm']
        with self.assertRaises(KeyError):wasm_package(package(files))
if __name__=='__main__':unittest.main()
