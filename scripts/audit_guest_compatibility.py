"""XDとコロシアムのアドレス、機械表現、関数表を一括点検する。"""

import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for title in ('xd', 'colosseum'):
        parser.add_argument('--' + title + '-source', type=Path, required=True, help='固定版の原作ソース')
        parser.add_argument('--' + title + '-engine', type=Path, required=True, help='各生成に使ったエンジンの作業ツリー')
        parser.add_argument('--' + title + '-audit', type=Path, required=True, help='生成済みの静的検査ルート')
    parser.add_argument('--port-source', type=Path, required=True, help='固定共通portのソース')
    parser.add_argument('--colosseum-apple-report', type=Path, required=True, help='コロシアムのAppleリンク報告ZIP')
    parser.add_argument('--output', type=Path, required=True, help='集計JSONの保存先')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    repository = Path(__file__).resolve().parents[1]
    tools = repository / 'native-ios/tools'
    machine_report = args.output / 'machine-representation.json'
    subprocess.run([sys.executable, tools / 'audit_guest_addresses.py',
                    '--xd', args.xd_source, '--colosseum', args.colosseum_source, '--port', args.port_source,
                    '--xd-compiled', args.xd_audit, '--colosseum-compiled', args.colosseum_audit,
                    '--xd-bindings', '--output', args.output / 'addresses.json'], check=True)
    subprocess.run([sys.executable, tools / 'audit_machine_representation.py',
                    '--xd-source', args.xd_source, '--colosseum-source', args.colosseum_source,
                    '--port-source', args.port_source,
                    '--xd-ir', args.xd_audit / 'build/native-ios-xd-audit',
                    '--colosseum-ir', args.colosseum_audit / 'build/native-ios-colosseum-audit',
                    '--output', machine_report], check=True)
    for title, audit, engine, link_report in (
        ('xd', args.xd_audit, args.xd_engine, ()),
        ('colosseum', args.colosseum_audit, args.colosseum_engine,
         ('--apple-report', args.colosseum_apple_report)),
    ):
        result = subprocess.check_output([sys.executable, repository / 'scripts/audit_function_registry.py',
                                          '--game', title, '--root', audit, '--source', engine,
                                          '--machine-report', machine_report, *link_report])
        (args.output / (title + '-functions.json')).write_bytes(result)


if __name__ == '__main__':
    main()
