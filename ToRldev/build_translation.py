"""Rebuild Oni Uta CP1251 scripts using a clean RLdev checkout and an XLSX translation."""
from __future__ import annotations
import argparse
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE=Path(__file__).resolve().parent


def normalize_native(text):
    substitutions={'—':'-','–':'-','−':'-','…':'...','«':'"','»':'"','「':'"','」':'"','『':'"','』':'"','“':'"','”':'"','„':'"','‘':"'",'’':"'",'\u00a0':' ','ë':'ё','́':'','－':'-','\u3000':' '}
    # Established workbook correction: a Persian fragment accidentally replaced a Russian prefix.
    return ''.join(substitutions.get(c,c) for c in text).replace('چندдневной','несколькодневной')


def resource_strings(path):
    return dict(re.findall(r'^<(\d{4})>\s*(.*)$',path.read_text(encoding='utf-8-sig'),re.M))


def patch_save_captions(work):
    pairs={}
    for reference in json.loads((HERE/'legacy_titles.json').read_text(encoding='utf-8')):
        strings=resource_strings(work/(reference['scene']+'.utf'))
        title=strings.get(reference['resource'],'')
        if title and re.search('[А-Яа-яЁё]',title):pairs[reference['legacy']]=title
    script=work/'SEEN9996.org'
    text=script.read_text(encoding='utf-8-sig')
    if re.search(r'^\s*@9000\s*$',text,re.M):raise RuntimeError('SEEN9996.org is already patched; decompile the original scripts into Seen3.')
    lines=[line for line in text.splitlines() if '= SaveInfo(' in line]
    if len(lines)!=1:raise RuntimeError('Unexpected SEEN9996.org SaveInfo structure.')
    text=text.replace(lines[0],lines[0]+'\ngosub @9000',1)
    def literal(value):return "'"+value.replace('\\','\\\\').replace("'","\\'")+"'"
    body=['  @9000']
    for label,(old,new) in enumerate(sorted(pairs.items()),9001):
        body.extend([f'goto_unless(strcmp(strS[0], {literal(old)}) == 0) @{label}',f'strS[0] = {literal(new)}','ret',f'  @{label}'])
    body.append('ret')
    text,count=re.subn(r'eof\s+halt\s*$',lambda _: '\n'.join(body)+'\neof\nhalt\n',text)
    if count!=1:raise RuntimeError('Unexpected SEEN9996.org ending.')
    script.write_text(text,encoding='utf-8')
    def cbytes(value,encoding):return '"'+''.join(f'\\x{b:02x}' for b in value.encode(encoding))+'"'
    header=['/* Exact legacy RU_F scene captions, for display compatibility only. */','static const struct { const char* oldTitle; const char* nativeTitle; } g_LegacyTitles[] = {']
    header.extend('{'+cbytes(old,'ascii')+','+cbytes(new,'cp1251')+'},' for old,new in sorted(pairs.items()))
    header.append('};')
    (work/'legacy_titles.h').write_text('\n'.join(header)+'\n',encoding='ascii')
    return len(pairs)


def patch_compiler(rldev):
    # Keep the overlay limited to the three compiler files changed for Oni Uta.
    for source in (HERE/'compiler').glob('*.py'):
        target=rldev/'compiler'/source.name
        if source.resolve()!=target.resolve() and (not target.exists() or source.read_bytes()!=target.read_bytes()):shutil.copy2(source,target)
    kfn=rldev/'lib/reallive.kfn'
    text=kfn.read_text(encoding='utf-8-sig')
    text=re.sub(r'^(\s*)fun TONECURVE_ALLOBJECT_OFF2\b(.*)$',r'\1// fun TONECURVE_ALLOBJECT_OFF2\2 // Oni Uta: duplicate opcode prototype.',text,flags=re.M)
    kfn.write_text(text,encoding='utf-8')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    default=HERE if (HERE/'rlc.py').exists() else HERE.parent/'Rldev-p'
    parser.add_argument('--rldev',type=Path,default=default)
    parser.add_argument('--source',type=Path,default=Path('Seen3'))
    parser.add_argument('--resources',type=Path,help='Original UTF folder; defaults to --source.')
    parser.add_argument('--xlsx',type=Path,default=Path('oniuta.xlsx'))
    parser.add_argument('--ini',type=Path,default=Path('GAMEEXE.INI'))
    parser.add_argument('--output',type=Path,default=Path('SEEN.TXT'))
    parser.add_argument('--keep-sources',type=Path,help='Copy generated ORG/UTF/TXT files here for inspection.')
    parser.add_argument('--install',type=Path,help='Additionally copy the built SEEN.TXT into this game directory.')
    args=parser.parse_args()
    rldev=args.rldev.resolve()
    def at_compiler(path):return path.resolve() if path.is_absolute() else (rldev/path).resolve()
    source=at_compiler(args.source);resources=at_compiler(args.resources or args.source)
    workbook=at_compiler(args.xlsx);ini=at_compiler(args.ini);output=at_compiler(args.output)
    for path in [rldev/'rlc.py',rldev/'kprl.py',rldev/'lib/reallive.kfn',workbook,ini,HERE/'names.json']:
        if not path.is_file():parser.error(f'Missing required file: {path}')
    scenes=sorted(source.glob('*.org'))
    if not scenes:parser.error(f'No original ORG scripts in {source}.')
    if not resources.is_dir():parser.error(f'Original UTF folder missing: {resources}')
    for scene in scenes:
        match=re.search(r"#resource\s+'([^']+)'",scene.read_text(encoding='utf-8-sig'))
        if match and not (resources/match.group(1)).is_file():parser.error(f'Missing original resource: {resources/match.group(1)}')
    import openpyxl  # Installed by requirements.txt; fail before changing the compiler.
    patch_compiler(rldev)
    spec=importlib.util.spec_from_file_location('oniuta_utfdump',HERE/'utfdump.py')
    importer=importlib.util.module_from_spec(spec);spec.loader.exec_module(importer)
    importer.apply_ru_f=normalize_native
    with tempfile.TemporaryDirectory(prefix='oniuta_build_',dir=rldev) as temporary:
        work=Path(temporary)
        for scene in scenes:shutil.copy2(scene,work/scene.name)
        for utf in resources.glob('*.utf'):shutil.copy2(utf,work/utf.name)
        for override in (HERE/'scenario_overrides').glob('*.org'):
            if not (work/override.name).exists():raise RuntimeError(f'Override has no matching original: {override.name}')
            shutil.copy2(override,work/override.name)
        importer.cmd_from_xlsx([str(resources),str(workbook),str(work)], scenario_dir=work)
        internal=work/'SEEN9999.utf'
        text=internal.read_text(encoding='utf-8').replace('０：環境設定\\r１：セーブメニュー\\r２：ロードメニュー','0: Настройки\\r1: Сохранение\\r2: Загрузка')
        internal.write_text(text,encoding='utf-8')
        captions=patch_save_captions(work)
        subprocess.run([sys.executable,str(rldev/'rlc.py'),'-e','utf8','-x','cp1251','-G','ONIU','-i',str(ini),*[str(p) for p in sorted(work.glob('*.org'))]],cwd=work,check=True)
        compiled=sorted(work.glob('Seen*.TXT'))
        if len(compiled)!=len(scenes):raise RuntimeError(f'Expected {len(scenes)} compiled scenes, got {len(compiled)}')
        archive=work/'SEEN.TXT'
        subprocess.run([sys.executable,str(rldev/'kprl.py'),'-a','-G','ONIU',str(archive),*[str(p) for p in compiled]],cwd=rldev,check=True)
        output.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(archive,output)
        shutil.copy2(work/'legacy_titles.h',output.parent/'legacy_titles.h')
        if args.keep_sources:
            destination=at_compiler(args.keep_sources)
            destination.mkdir(parents=True,exist_ok=True)
            for p in work.iterdir():
                if p.is_file():shutil.copy2(p,destination/p.name)
        if args.install:
            destination=args.install.resolve()
            if not (destination/'oni_sc.exe').is_file():raise RuntimeError(f'Not an Oni Uta game folder: {destination}')
            shutil.copy2(output,destination/'SEEN.TXT')
    print(f'Built {len(scenes)} CP1251 scenes; {captions} legacy captions: {output}')
    print(f'DLL caption header: {output.parent/"legacy_titles.h"}')

if __name__=='__main__':
    try:main()
    except subprocess.CalledProcessError as error:
        raise SystemExit(f'RLdev failed (exit code {error.returncode}); see compiler output above.')
