"""Verify reviewed build inputs before uFBT can extract or execute them (Linux CI)."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import tarfile

from build_targets import PINS_PATH, read_url


def verified_download(asset, path):
    data = path.read_bytes() if path.exists() else read_url(asset['url'])
    if hashlib.sha256(data).hexdigest() != asset['sha256']:
        raise ValueError(f'{path.name}: checksum mismatch; no build input was executed')
    path.write_bytes(data)
    return path


def prepare(target_id, directory):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise ValueError('The reviewed CI toolchain is Linux x86_64 only')
    pins = json.loads(PINS_PATH.read_text())
    target = pins['targets'][target_id]
    toolchain = pins['toolchains'][target['toolchain']]
    directory.mkdir(parents=True, exist_ok=False)
    sdk = verified_download(target, directory/'sdk.zip')
    archive = verified_download(toolchain, directory/'toolchain.tar.gz')
    toolchain_root = directory/'tools/toolchain'
    toolchain_root.mkdir(parents=True)
    # Python's data filter rejects escaping paths, unsafe links and special files.
    with tarfile.open(archive) as source:
        source.extractall(toolchain_root, filter='data')
    folders = list(toolchain_root.iterdir())
    if len(folders) != 1 or not folders[0].is_dir():
        raise ValueError('Unexpected toolchain archive layout')
    installed = toolchain_root/'x86_64-linux'
    folders[0].rename(installed)
    if (installed/'VERSION').read_text().strip() != toolchain['version']:
        raise ValueError('Toolchain version differs from its reviewed pin')
    (toolchain_root/'current').symlink_to('x86_64-linux', target_is_directory=True)
    return {'VERIFIED_SDK': str(sdk), 'UFBT_HOME': str(directory/'ufbt'),
            'FBT_TOOLCHAIN_PATH': str(directory/'tools'), 'FBT_TOOLCHAIN_VERSION': toolchain['version']}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', required=True)
    parser.add_argument('--directory', type=Path, required=True)
    args = parser.parse_args()
    variables = prepare(args.target, args.directory.resolve())
    with open(os.environ['GITHUB_ENV'], 'a') as output:
        for name, value in variables.items():
            output.write(f'{name}={value}\n')
    print(f'{args.target}: SDK and toolchain match reviewed checksums')
