"""Resolve the six latest stable firmware releases in each supported family."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
from urllib.request import Request, urlopen
from zipfile import ZipFile
from io import BytesIO

PER_FAMILY = 6
PINS_PATH = Path(__file__).resolve().parents[1]/'.github/sdk-pins.json'
REPOSITORIES = {
    'official': 'flipperdevices/flipperzero-firmware',
    'unleashed': 'DarkFlippers/unleashed-firmware',
}


def read_url(url):
    headers = {'User-Agent': 'ESP32-GATTacker-build', 'Accept': 'application/vnd.github+json'}
    if url.startswith('https://api.github.com/') and os.environ.get('GH_TOKEN'):
        headers['Authorization'] = 'Bearer '+os.environ['GH_TOKEN']
    with urlopen(Request(url, headers=headers), timeout=45) as response:
        return response.read()


def stable_releases(family, releases):
    pattern = r'\d+\.\d+\.\d+' if family == 'official' else r'unlshd-\d{3}'
    tags = {release['tag_name'] for release in releases
            if not release.get('draft') and not release.get('prerelease')
            and re.fullmatch(pattern, release['tag_name'])}
    key = lambda tag: tuple(int(part) for part in re.findall(r'\d+', tag))
    selected = sorted(tags, key=key, reverse=True)[:PER_FAMILY]
    if len(selected) != PER_FAMILY:
        raise ValueError(f'{family}: need {PER_FAMILY} stable releases, found {len(selected)}')
    return selected


def resolve(app_version, pins=None):
    pins = pins if pins is not None else json.loads(PINS_PATH.read_text())
    targets = []
    for family, repository in REPOSITORIES.items():
        releases = json.loads(read_url(f'https://api.github.com/repos/{repository}/releases?per_page=100'))
        for version in stable_releases(family, releases):
            identifier = f'official-{version}' if family == 'official' else version.replace('unlshd-', 'unleashed-')
            pinned = pins['targets'].get(identifier)
            if not pinned:
                raise ValueError(f'{identifier}: SDK has no reviewed checksum. Run --refresh-pins and review the pin changes in a PR.')
            if pinned['version'] != version or pinned['family'] != family:
                raise ValueError(f'{identifier}: SDK pin identity differs')
            toolchain = pins['toolchains'][pinned['toolchain']]
            targets.append({
                'id': identifier, 'family': family, 'version': version,
                'api_major': pinned['api_major'], 'api_minor': pinned['api_minor'],
                'sdk_url': pinned['url'], 'sdk_sha256': pinned['sha256'],
                'toolchain': pinned['toolchain'], 'toolchain_sha256': toolchain['sha256'],
                'file': f'ESP32-GATTacker-{identifier}.fap',
            })
    return {'schema': 1, 'per_family': PER_FAMILY, 'app_version': app_version, 'targets': targets}


def refresh_pins():
    """Explicit trust update: review and commit this diff before CI uses new SDKs."""
    old = json.loads(PINS_PATH.read_text()) if PINS_PATH.exists() else {'targets': {}, 'toolchains': {}}
    pins = {'schema': 1, 'targets': {}, 'toolchains': {}}
    for family, repository in REPOSITORIES.items():
        releases = json.loads(read_url(f'https://api.github.com/repos/{repository}/releases?per_page=100'))
        by_tag = {release['tag_name']: release for release in releases}
        for version in stable_releases(family, releases):
            identifier = f'official-{version}' if family == 'official' else version.replace('unlshd-', 'unleashed-')
            host = (f'https://update.flipperzero.one/builds/firmware/{version}' if family == 'official'
                    else f'https://unleashedflip.com/fw/{version}')
            filename = f'flipper-z-f7-sdk-{version}.zip'
            url = f'{host}/{filename}'
            data = read_url(url)
            checksum = hashlib.sha256(data).hexdigest()
            if identifier in old['targets'] and checksum != old['targets'][identifier]['sha256']:
                raise ValueError(f'{identifier}: existing SDK bytes changed; refusing to replace its pin')
            # Unleashed also publishes the SDK on GitHub. Cross-check the vendor mirror.
            asset = next((asset for asset in by_tag[version].get('assets', []) if asset['name'] == filename), None)
            if asset and asset.get('digest') != 'sha256:'+checksum:
                raise ValueError(f'{identifier}: SDK differs from the GitHub release digest')
            with ZipFile(BytesIO(data)) as archive:
                api = archive.read('sdk_headers/f7_sdk/targets/f7/api_symbols.csv').decode()
                script = archive.read('scripts/toolchain/fbtenv.sh').decode()
            api_version = re.search(r'^Version,\+,([0-9]+)\.([0-9]+),', api, re.MULTILINE)
            toolchain_version = re.search(r'FBT_TOOLCHAIN_VERSION="\$\{FBT_TOOLCHAIN_VERSION:-"([0-9]+)"\}"', script)
            if not api_version or not toolchain_version:
                raise ValueError(f'{identifier}: SDK metadata missing')
            number = toolchain_version[1]
            toolchain_id = f'linux-x86_64-{number}'
            pins['targets'][identifier] = {'family': family, 'version': version,
                'url': url, 'sha256': checksum, 'api_major': int(api_version[1]),
                'api_minor': int(api_version[2]), 'toolchain': toolchain_id}
            if toolchain_id not in pins['toolchains']:
                toolchain_url = f'https://update.flipperzero.one/builds/toolchain/gcc-arm-none-eabi-12.3-x86_64-linux-flipper-{number}.tar.gz'
                toolchain_hash = hashlib.sha256(read_url(toolchain_url)).hexdigest()
                if toolchain_id in old['toolchains'] and toolchain_hash != old['toolchains'][toolchain_id]['sha256']:
                    raise ValueError(f'{toolchain_id}: existing toolchain bytes changed')
                pins['toolchains'][toolchain_id] = {'version': number, 'url': toolchain_url, 'sha256': toolchain_hash}
            print(f'{identifier}: {checksum}', flush=True)
    PINS_PATH.write_text(json.dumps(pins, indent=2)+'\n')


def finalize(path, directory):
    manifest = json.loads(path.read_text())
    expected = {target['file'] for target in manifest['targets']}
    actual = {file.name for file in directory.glob('*.fap')}
    if actual != expected:
        raise ValueError(f'Release binaries differ: missing={expected-actual}, unexpected={actual-expected}')
    for target in manifest['targets']:
        target['sha256'] = hashlib.sha256((directory/target['file']).read_bytes()).hexdigest()
    path.write_text(json.dumps(manifest, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--release-dir', type=Path)
    parser.add_argument('--refresh-pins', action='store_true', help='Explicitly download and pin the latest six SDKs per family; review the resulting diff before committing')
    args = parser.parse_args()
    if args.refresh_pins:
        refresh_pins()
    elif not args.output:
        parser.error('--output is required unless refreshing pins')
    elif args.release_dir:
        finalize(args.output, args.release_dir)
    else:
        fam = (Path(__file__).resolve().parents[1]/'application.fam').read_text()
        version = re.search(r'fap_version=\((\d+), (\d+), (\d+)\)', fam)
        if not version:
            raise SystemExit('application.fam has no release version')
        manifest = resolve('v'+'.'.join(version.groups()))
        args.output.write_text(json.dumps(manifest, indent=2)+'\n')
        if os.environ.get('GITHUB_OUTPUT'):
            with open(os.environ['GITHUB_OUTPUT'], 'a') as output:
                output.write('matrix='+json.dumps({'include': manifest['targets']}, separators=(',', ':'))+'\n')
        print('\n'.join(f"{row['family']} {row['version']} / API {row['api_major']}.{row['api_minor']}"
                        for row in manifest['targets']))
