# Windows 일반 사용자 SFTP 검증

2026-12-05 보고: AD로 관리되는 PC에서 로컬 Administrators 소속이 아닌 Users 권한 계정은 SFTP 업로드에 실패할 수 있습니다. 이 문서는 해당 수정의 범위와 다음 Windows PC에서 수행할 검증을 기록합니다. 수정은 Windows 1.2.26에 포함하며, 기존 `release/1.2.25/` 배포 파일은 보존합니다. 배포 파일과 검증 범위는 [1.2.26 릴리스 노트](releases/1.2.26.md)에서 확인할 수 있습니다.

## 변경과 원인 확인 범위

내부 SSH 프로세스와 통신하는 출력 파이프는 `CreateNamedPipeW`에 보안 설명자를 전달하지 않고, 같은 프로세스에서 쓰기 끝을 `GENERIC_WRITE`로 열었습니다. 이 경로를 현재 프로세스의 실제 사용자 SID에 읽기·쓰기 권한을 명시하는 방식으로 변경했습니다. AD 계정 이름을 조회하거나 관리자 그룹에 속할 필요가 없으며, 다른 사용자에게 파이프 접근 권한을 추가하지 않습니다. 원격 클라이언트 차단, 비동기 I/O, 필요한 핸들만 자식에게 상속하는 동작을 유지합니다.

[Microsoft의 named pipe 접근 권한 문서](https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-security-and-access-rights)는 기본 ACL과 쓰기 끝을 열 때의 접근 검사를 설명합니다. 기본 ACL 의존성을 제거한 수정이며, 사용자 PC의 오류 문구·Windows 실행 결과가 없어 이 경로가 보고된 증상의 유일한 원인이라고 확정하지 않습니다.

업로드 원본은 계속 읽기 전용으로 엽니다. 로컬 파일을 열거나 조회할 수 없으면 해당 작업과 Windows 오류 번호를 표시합니다. 원격 서버의 권한 거부 메시지와 구분하며, 로컬 파일 열기 실패 후 연결을 유지합니다. 관리자 권한 상승이나 서버 파일 권한 변경은 수행하지 않습니다.

## 자동 회귀 검사

`tests/sftp_permissions_test.inc`는 기존 SFTP 통합 검사에서 실행됩니다. 호출 스레드의 토큰에서 Administrators를 deny-only로 만들고 관리자 특권을 제거한 뒤, 관리자 그룹이 비활성인지 검사합니다. 경로 탐색에 사용하는 `SeChangeNotifyPrivilege`는 Windows API의 기본 동작에 따라 유지합니다. 실제 내부 파이프·SSH 엔진·독립 루프백 SFTP 서버를 통해 다음 동작을 확인합니다.

- 쓰기 열기가 실제 거부되는 읽기 전용 로컬 파일의 업로드와 다운로드.
- 누락·독점 잠금 파일의 구체적인 로컬 오류, 연결 유지와 재시도 성공.
- 서버에 저장한 업로드와 내려받은 파일이 원본 바이트와 일치하는지 확인.

테스트를 관리자 계정에서 시작하면 `CreateProcessW`가 생성하는 SSH 자식 프로세스는 부모 프로세스의 토큰을 사용합니다. 호출 스레드의 제한 토큰 검사는 파이프 생성·열기와 로컬 파일 접근 회귀 검사이며, 앱 전체가 일반 사용자 계정으로 실행되는지의 검증을 대신하지 않습니다. LocalSystem에서는 이 검사를 거부합니다.

```powershell
# 일반 사용자 계정의 PowerShell에서 저장소 루트를 작업 폴더로 사용
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -EngineOnly
npm --prefix tests/ssh ci --ignore-scripts --omit=optional
node tests/ssh/sftp-integration.cjs
```

결과 파일은 `build/sftp-test-*/`에만 생성합니다. 실제 접속 정보·사용자 파일은 사용하지 않습니다.

## AD Users 계정에서 확인할 항목

1. 로컬 Administrators 소속이 아닌 AD 계정으로 로그인하고 wShell을 일반 실행합니다.
2. 해당 계정이 읽을 수 있는 로컬 파일과 서버에서 쓸 수 있는 대상 폴더를 사용해 `>` 버튼 및 Explorer 끌어 놓기 업로드를 확인합니다. 읽기 전용 원본도 포함합니다.
3. 다운로드와 같은 탭에서의 재시도를 확인하고, 다른 탭의 연결이 유지되는지 확인합니다.
4. 실패하면 오류 문구와 Windows 오류 번호, 연결·목록 조회 성공 여부, 버튼/끌어 놓기 중 어떤 방식이었는지를 기록합니다. 로컬 파일 ACL, 서버 권한, 조직의 실행 제한은 각각 확인해야 합니다.

## 이번 환경의 검증 결과

- `python3 scripts/build-windows-linux.py --jobs 4`: 앱·Windows 회귀 테스트 EXE 교차 컴파일, 단일 EXE·ZIP·내장 리소스·DLL 의존성 정적 검사 통과. 1.2.26 준비 빌드는 `build/packages/1.2.26/windows-x64/wShell.exe`에 생성했습니다. 배포 파일과 출처는 [릴리스 노트](releases/1.2.26.md)에서 확인할 수 있습니다.
- `python3 -m unittest discover -s tests -p 'test_*.py'`: 호스트 테스트 60개 통과.
- `node --check tests/ssh/sftp-integration.cjs`: JavaScript 구문 검사 통과.
- 변경 문서의 상대 링크·경로와 `git diff --check`: 확인 완료.
- Windows/AD 계정 실행 환경이 없어 `node tests/ssh/sftp-integration.cjs`의 새 제한 토큰 검사, 일반 계정의 실제 파이프 접근·SSH·UI 검증은 미실행입니다. Linux 빌드 성공을 이 검사의 통과로 표시하지 않습니다.
