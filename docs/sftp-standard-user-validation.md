# Windows 일반 사용자 SFTP 검증

2026-12-05 보고: AD로 관리되는 PC에서 로컬 Administrators 소속이 아닌 Users 권한 계정은 SFTP 업로드에 실패할 수 있습니다. 이후 사용자는 **`>` 버튼은 정상이며, 일반 실행했다고 인식한 상태에서 바탕화면·다운로드 등 일반 폴더의 파일을 준비가 끝난 REMOTE 목록에 새로 끌어도 계속 거절된다**고 확인했습니다. 후속 1.2.27 진단에서 실제 wShell 프로세스의 권한 상승을 확인했으며, 사용자는 NGS 등 외부 프로그램을 통해 실행했다고 답했습니다.

1.2.26의 파이프 권한 변경은 이 드래그 전용 증상의 해결로 확정하지 않습니다. 기존 변경·검증 범위는 [1.2.26 릴리스 노트](releases/1.2.26.md)에 보존하고, 드래그 상태 갱신과 진단 추가는 [1.2.27 릴리스 노트](releases/1.2.27.md)에 기록합니다.

같은 날 사용자는 일반 권한(`Process elevated: no`, `Process integrity: 0x00002000`)에서 Explorer → REMOTE 드래그 업로드가 정상적으로 된다고 확인했습니다. 이번 드래그 거절은 NGS 호출 경로에서 확인한 높은 실행 권한과 일반 권한 Explorer 사이의 Windows 드래그 제한으로 정리합니다. 확인 범위는 해당 사용자 PC의 수동 드래그 업로드이며, NGS 호출 시 권한이 올라가는 구체적인 설정과 전체 Windows 회귀 검증은 별도입니다.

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

## 계속되는 Explorer 드롭 거절 진단

1. 기존 wShell 창을 모두 종료하고 1.2.27 EXE를 일반 실행합니다. 원래 계정과 SFTP 대상 폴더를 사용합니다.
2. REMOTE 목록이 준비된 뒤 일반 로컬 파일을 목록 안에 끌어 놓습니다. 거절 표시가 나면 드래그를 취소합니다.
3. REMOTE 파일 목록을 우클릭하고 **File drop diagnostics...**를 선택합니다. 본문을 선택해 복사합니다. 진단 보고서는 디스크에 자동 저장하거나 외부로 전송하지 않습니다.
4. `Drag events`의 enter가 0이면 이 탭이 OLE 드래그를 받은 적이 없다는 뜻입니다. 드래그를 실제로 시도했는지와 실행 권한·Windows의 전달 경로를 확인합니다. enter가 증가하면 `CF_HDROP`, offered/returned effect, connected/busy를 보고 앱의 수락 판단을 구분합니다. CF_HDROP `0x00000000`은 파일 경로 형식이 제공된다는 뜻이고, 반환 effect의 `0x00000001`은 복사 허용입니다.

진단에는 현재 프로세스의 `TokenElevation`과 무결성 수준이 포함됩니다. 조회할 수 없으면 `unknown`과 Windows 오류 번호를 표시하며, 일반 실행이라는 사용자 설명만으로 이 값을 추정하지 않습니다.

## NGS 실행 경로에서 확인한 권한 상승

2026-12-05에 제공된 1.2.27 진단의 핵심 값은 다음과 같습니다. 사용자 원본 로그는 `resources/`에만 보존하고 Git·배포에는 포함하지 않습니다.

| 항목 | 값 | 확인한 상태 |
| --- | --- | --- |
| REMOTE connected / busy | `yes / no` | 연결되어 있고 작업 중이 아님 |
| Drop target registered | `yes` | 앱이 드롭 대상을 등록함 |
| Drag events | `0 / 0 / 0` | 이 탭의 OLE 드래그 콜백에 도달하지 않음 |
| CF_HDROP | `not queried` | 파일 형식을 조회하는 단계에 도달하지 않음 |
| Process elevated | `yes` | wShell 프로세스의 권한 상승 확인 |
| Process integrity | `0x00003000` | High 무결성 수준 |

일반 권한 Explorer에서 끌었다면 Windows의 권한 경계 차단 조건과 일치합니다. [Microsoft COM 문서](https://learn.microsoft.com/en-us/windows/win32/com/the-com-elevation-moniker)는 일반 권한 앱에서 권한 상승한 앱으로의 드래그 앤 드롭을 허용하지 않는다고 설명합니다. `>` 업로드는 외부 Explorer의 드래그 전달을 거치지 않으므로 두 방식의 결과가 달라질 수 있습니다. 서버 권한이나 파일 형식 거부로 해석하지 않습니다.

배포한 1.2.27 EXE의 내장 manifest는 `asInvoker`, `uiAccess=false`입니다. `asInvoker`는 실행한 프로세스의 권한을 따르며 자동으로 일반 권한으로 낮추지 않습니다. [Microsoft manifest 설명](https://learn.microsoft.com/en-us/windows/win32/sbscs/application-manifests#trustinfo) 사용자가 확인한 NGS 호출 경로와 이 설정을 함께 점검해야 합니다. 현재 로그에는 NGS의 토큰이나 호환성 설정이 없으므로, NGS 자체의 권한 상속과 외부 프로그램의 관리자 실행 설정 중 어느 경로인지는 확정하지 않습니다.

1. NGS를 일반 권한으로 실행할 수 있는 환경이면 기존 wShell 창을 모두 닫고, 일반 권한 NGS에서 다시 호출합니다. NGS의 외부 프로그램 등록에 관리자 실행 옵션이 있는지도 확인합니다.
2. 직접 실행하는 경우 `wShell.exe`의 **속성 → 호환성 → 관리자 권한으로 이 프로그램 실행**, 바로가기의 **속성 → 바로가기 → 고급 → 관리자 권한으로 실행**이 선택되어 있는지 확인하고, 의도하지 않은 설정이면 해제한 뒤 탐색기에서 실행합니다.
3. 진단에 `Process elevated: no`, `Process integrity: 0x00002000`이 표시되는지 확인하고 드래그를 다시 시도합니다. 이번 보고에서는 이 상태에서 실제 드래그 업로드 성공을 사용자가 확인했습니다.
4. NGS가 관리자 권한 실행을 필수로 요구한다면 그 요구를 임의로 바꾸지 않습니다. 일반 권한으로 따로 실행한 wShell에서 SFTP를 열거나 현재 창의 `>` 업로드를 사용합니다. NGS 호출을 그대로 유지해야 하는 경우에는 일반 권한 UI 실행과 접속 인자 전달을 별도로 설계·검증해야 합니다.

이 진단에 따라 관리자 실행을 추가하거나 UIPI 메시지 필터를 완화하지 않습니다. 일반 권한 실행에서 업로드 성공을 확인했으며 기존 릴리스 파일은 변경하지 않습니다. 이 사용자 확인을 관리자 그룹·특권 제한 자동 검사나 Windows/AD·NGS 전체 회귀 검증 통과로 확대하지 않습니다.

## 드래그 상태 회귀 검사

`tests/file_drag_test.cpp`는 실제 등록한 드롭 대상의 콜백을 호출하여 작업 중→준비 완료→다시 작업 중, 복사 전용 효과, 거절·취소와 데이터 참조 수명을 검사합니다. 상태가 바뀌면 같은 드래그의 수락 판단도 바뀌어야 합니다. 첫 진입의 거절을 계속 유지하던 기존 구현에서 실패하는 회귀 검사입니다. 이 결함은 사용자에게서 확인한 **준비 후 새로 시작해도 계속 거절되는 증상**과 구분합니다.

```powershell
.tools\cmake-4.4.4-windows-x86_64\bin\ctest.exe --test-dir build/native/workspace -R '^file-drag$' --output-on-failure
```

실제 Explorer 전달을 우회하는 콜백 검사만으로 사용자 PC의 문제 해결을 판정하지 않습니다. Linux/Wine의 외부 프로세스 OLE 검사도 Windows/AD Users·NGS 실기 검증을 대신하지 않습니다. 실행한 검사와 남은 항목은 [1.2.27 릴리스 노트](releases/1.2.27.md)를 따릅니다.

## 1.2.26 준비 환경의 검증 결과

- `python3 scripts/build-windows-linux.py --jobs 4`: 앱·Windows 회귀 테스트 EXE 교차 컴파일, 단일 EXE·ZIP·내장 리소스·DLL 의존성 정적 검사 통과. 1.2.26 준비 빌드는 `build/packages/1.2.26/windows-x64/wShell.exe`에 생성했습니다. 배포 파일과 출처는 [릴리스 노트](releases/1.2.26.md)에서 확인할 수 있습니다.
- `python3 -m unittest discover -s tests -p 'test_*.py'`: 호스트 테스트 60개 통과.
- `node --check tests/ssh/sftp-integration.cjs`: JavaScript 구문 검사 통과.
- 변경 문서의 상대 링크·경로와 `git diff --check`: 확인 완료.
- Windows/AD 계정 실행 환경이 없어 `node tests/ssh/sftp-integration.cjs`의 새 제한 토큰 검사, 일반 계정의 실제 파이프 접근·SSH·UI 검증은 미실행입니다. Linux 빌드 성공을 이 검사의 통과로 표시하지 않습니다.
