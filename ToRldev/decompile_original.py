"""Decompile original Oni Uta scripts while avoiding secondary XOR on compiler 10002."""
import argparse
from pathlib import Path
import struct
import sys

HERE=Path(__file__).resolve().parent

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive',type=Path)
    parser.add_argument('--rldev',type=Path,default=HERE if (HERE/'kprl.py').exists() else HERE.parent/'Rldev-p')
    parser.add_argument('--output',type=Path,default=Path('Seen3'))
    args=parser.parse_args()
    compiler=args.rldev.resolve();archive=args.archive.resolve()
    if not (compiler/'kprl.py').is_file():parser.error(f'RLdev not found: {compiler}')
    if not archive.is_file():parser.error(f'Original archive not found: {archive}')
    output=args.output.resolve() if args.output.is_absolute() else compiler/args.output
    if output.exists() and any(output.iterdir()):parser.error(f'Output folder must be empty: {output}')
    sys.path.insert(0,str(compiler))
    from decompiler import rlcmp
    import kprl
    original=rlcmp.decompress_file
    def decompress(data,game_keys=None):
        version=struct.unpack_from('<I',data,4)[0]
        return original(data,game_keys=[] if version==10002 else game_keys)
    rlcmp.decompress_file=decompress
    sys.argv=[str(compiler/'kprl.py'),'-d','-G','ONIU','-e','UTF-8','-o',str(output),str(archive)]
    kprl.main()
    print(f'Original sources: {output}')

if __name__=='__main__':main()
