# Conflict Manager 검증 기록

최초 검증일: 2026-12-02, 창 크기 변경 수정 추가 검증일: 2026-12-04 (Asia/Seoul).
기준: `a93d0bd4c1871bc442165c792c1433984bd1cde5`의 사용자 포크에 적용한 로컬 변경사항.
환경: macOS 27.2.1, arm64, Apple clang 21.0.0, 시스템 ncurses/pthread, Python 3.
`pkg-config`는 설치되어 있지 않으며 Makefile의 기존 ncurses 대체 경로로 빌드했다.

## 기능 및 기존 회귀 검사

| 검사 | 결과 | 비고 |
| --- | --- | --- |
| `python3 misc/test/test-conflict.py` | 36개 중 35개 통과, 1개 skip | POSIX 엔진 |
| `python3 misc/test/test-conflict-ui.py` | 16개 통과 | 실제 nnn을 PTY에서 실행. 화면 전체를 검사하는 resize 회귀 2개 포함 |
| `python3 misc/test/test-listing-selection.py` | 기존 10개 통과 | 목록 모드·경로 특수문자 회귀 |
| **합계** | **61개 통과, 1개 skip** | `make test-conflict`로 재현 |
| `python3 misc/test/test-quitcd-fish.py` | 기존 3개 skip | fish 미설치. 위 합계에 포함하지 않음 |

엔진은 파일·폴더 대치, 다단계 병합, 이동, 건너뛰기, 중간 취소, 같은 유형에만 전체 적용, 파일/디렉터리 유형 불일치, 권한 오류, 심볼릭 링크, dangling 링크, 자기 자신 및 hardlink 복사, 하위·상위 경로, 이름의 공백·한글·줄바꿈·셸 문자, 기본 메타데이터 보존을 검증한다.

오류 주입으로 다음을 추가 검증했다.

- `mkdtemp()` 실패 시 소유하지 않은 기존 `.nnn-copy-XXXXXX` 경로를 정리하지 않음.
- 최종 rename 실패 시 기존 대상을 복구하고 원본을 유지함.
- 복구 rename도 실패하면 기존 대상이 임시 `old` 백업으로 남아 복구 가능함.
- 목적지의 결정 중 변경 및 부모 심볼릭 링크 교체를 탐지함.
- EXDEV를 주입한 이동이 복사 후 원본 삭제 경로를 통과함.

실제 다른 파일시스템으로의 이동 테스트는 `/dev/shm`이 없는 macOS에서 skip했다. EXDEV 분기 주입 테스트 통과와 실제 볼륨 간 테스트 미실행은 구분한다. Linux의 `/dev/shm`이 별도 장치일 경우 CI 테스트가 실제 볼륨 간 이동을 수행한다.

UI 검사는 p/v, 메타데이터 비교, 대치 추가 Y 확인, 디렉터리 병합 뒤 하위 충돌, Skip, 기본 Enter 취소, Esc, SIGINT 취소 후 정상 복귀, Space 전체 적용, Tab/좌우 화살표, 권한 오류, 완료한 루트의 선택 해제, 64x19 최소 크기, 작은 창 확대, 파일명 제어 문자 이스케이프를 포함한다.

## 2026-12-04 사용자 수동 검사에서 발견한 resize 결함

- 사용자가 보고한 수동 검사: 앞선 19개 성공. 마지막 창 축소·확대 검사에서 잔상, 안내 잘림, 취소 후 잔여 화면이 확인되어 실패로 기록했다.
- 원인: `delwin()`이 창 메모리만 해제한 뒤 이전 화면을 지우지 않았고, 작은 창 안내가 갱신 전 `xlines`에 의존했다.
- 수정: 매 프레임 빈 배경 위에 충돌 창을 합성하고 resize 이후에는 물리 화면을 다시 그린다. 현재 화면 치수를 동기화하고, 작은 창 안내는 첫 행에 너비를 제한해 출력한다. 창을 닫을 때는 탐색기를 전체 다시 그린다.
- 기존 자동 검사는 터미널 출력 기록에 문구가 포함되는지만 확인해 잔상을 놓쳤다. 추가 검사는 실제 프로그램의 curses 물리 화면 버퍼 전체를 캡처해 현재 창 바깥의 잔상, 안내 위치, 취소 후 충돌 창 잔여 여부를 확인한다. 검사 도구는 테스트에서만 컴파일하며 배포 실행 파일에 계측 코드를 넣지 않는다.
- 새 회귀 검사 2개는 수정 전 실패, 수정 후 통과했다. 131x36, 223x61, 80x25, 191x48, 64x19 연속 변경과 60x11 축소 후 191x48 확대를 포함한다.
- 2026-12-04 21:33 (Asia/Seoul), 사용자가 실제 macOS Terminal에서 마지막 수동 재검사 성공을 보고했다. 첨부 화면에서 85x16의 확대 안내 및 108x29, 176x56의 잔상 없는 충돌 창 복귀를 확인했다. 앞선 사용자 보고 19개와 합쳐 주요 수동 시나리오 20개 통과로 기록한다. 이는 최초 체크리스트 39개 전체 수행이나 미실행 Linux/실제 볼륨 간 검사 완료를 의미하지 않는다.

## 빌드 및 분석 검사

| 검사 | 결과 |
| --- | --- |
| 기본 기능 구성, `-O3 -Wall -Wextra -Wshadow -Werror` | 통과 |
| `O_NORL=0`, `-O1 -Werror` | readline 링크 빌드 통과 |
| `O_NOMOUSE=1 O_NOSSN=1 O_NOFIFO=1 O_NOLC=1`, `-O1 -Werror` | 축소 구성 빌드 통과 |
| ASan + UBSan 엔진 테스트 | 35개 통과, 실제 다른 파일시스템 테스트 1개 skip; 진단 없음 |
| `clang --analyze src/conflict.c` | 진단 없음 |
| `-D_XOPEN_SOURCE=600 -D_DEFAULT_SOURCE`를 외부에서 준 엔진 컴파일 | 통과. ncurses pkg-config 플래그와 feature macro 재정의 충돌 방지 |
| `./nnn -K` | 키 충돌 출력 없음, 종료 코드 0 |
| `./nnn -V` | 5.3, 종료 코드 0 |
| `git diff --check` | 통과 |

sanitizer 재현:

```sh
NNN_TEST_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  python3 misc/test/test-conflict.py
```

## 기존 선택 패치 검사

파일을 수정하지 않는 `patch --dry-run --batch -p1` 검사 결과:

| 기존 패치 | 결과 |
| --- | --- |
| colemak | 개별 적용 검사 통과 |
| gitstatus | 개별 적용 검사 통과. 기존 줄 번호 경고 있음 |
| namefirst | 개별 적용 검사 통과 |
| restorepreview | 21개 hunk 중 9번 실패 |

`restorepreview`는 별도 임시 디렉터리에서 `git show HEAD:src/nnn.c`로 추출한 **수정 전 원본에서도 같은 9번 hunk가 실패**했다. 이번 기능의 회귀가 아닌 기존 불일치로 분류했으며 패치 자체는 변경하지 않았다. 개별 dry-run 통과는 모든 패치 조합의 컴파일 통과를 의미하지 않는다.

## 실행하지 않은 검사와 남은 한계

- Linux에서의 실제 빌드·실행과 Ubuntu/macOS 원격 CI: 이 문서는 로컬 검증 기록으로 원격 CI 결과를 포함하지 않음. 게시 후 결과는 GitHub Actions에서 확인.
- `clang-tidy`, `cppcheck`, plugin shellcheck: 해당 도구가 로컬에 없어 실행하지 않음. 엔진의 Clang 정적 분석은 위와 별도로 통과.
- 모든 선택 패치 조합의 빌드 및 플랫폼 전체 매트릭스는 실행하지 않음.
- ACL·확장 속성·소유권·hardlink 관계 보존, sparse 복제, crash recovery, 적대적 경로 동시 변경 방어는 구현 범위 밖. 세부 동작은 `CONFLICT_MANAGER_KO.md` 참조.
- 구현·로컬 검증 후 사용자의 게시 요청에 따라 커밋과 push를 진행한다. 실제 게시 상태는 GitHub 기록으로 확인하며, 이 문서는 원격 CI 성공을 보증하지 않는다.
