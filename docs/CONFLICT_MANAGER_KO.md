# nnn Conflict Manager 구현 및 과제 설명

## 기준과 범위

- 사용자 저장소: `vanishsomeday/nnn`, 기준 커밋 `a93d0bd4c1871bc442165c792c1433984bd1cde5`.
- 확인 당시 원격에는 `master` 브랜치만 있었고 이슈와 PR은 없었다. 원본 `jarun/nnn`의 master와 동일했다.
- 제공된 6쪽 제안서의 복사·이동 충돌 해결 기능을 기준으로 구현했다.
- 제안서에 있는 역할 분담·브랜치·PR 절차는 협업 계획이다. 실제로 하지 않은 개인별 기여나 리뷰 기록을 만들지 않았다.
- 최초 지정 경로에는 로컬 저장소가 없어, 확인된 사용자 포크를 `오픈소스/nnn`으로 clone했다. 새 checkout은 깨끗한 상태였으며, 별도의 기존 checkout 변경사항은 확인하지 못했다.
- 구현·로컬 검증을 마친 뒤 사용자의 게시 요청에 따라 커밋과 원격 push를 진행한다. PR 및 실제 게시 상태는 GitHub 기록으로 확인한다.

## 사용 방법

```sh
make
./nnn
```

1. 원본 위치에서 Space로 파일이나 폴더를 선택한다. 여러 항목도 선택할 수 있다.
2. 대상 디렉터리로 이동해 `p`로 복사하거나 `v`로 이동한다. `Ctrl-P`, `Ctrl-V`도 유지된다.
3. 동명 항목이 있으면 비교 창을 표시한다. 기본 선택은 Cancel이다.
4. Tab 또는 좌우 화살표로 선택하고 Enter로 확인한다. `R/M/S`는 해당 버튼을 선택한다.
5. Replace는 추가로 `Y`를 입력해야 실행한다. Space는 같은 원본/대상 유형의 남은 충돌에 적용하는 체크박스다.
6. 완료·건너뛰기 수와 오류를 확인하고 아무 키나 누르면 탐색기로 돌아간다.

최소 화면 크기는 64열 x 17행이다. 화면이 작으면 확대 안내를 표시하며 Esc로 취소할 수 있다.
비교 창은 기존 nnn과 일관되게 영어로 표시한다. 한글 파일명은 현재 터미널 로케일을 사용한다.

## 요구사항과 실제 동작

| 제안서 항목 | 구현 동작 |
| --- | --- |
| 원본·대상 비교 | 공통 항목명과 원본·대상 두 열로 경로, 유형, 일반 파일 크기, 로컬 수정 시각을 정렬해 표시 |
| Replace | 원본을 임시 위치에 완성한 뒤 대상을 교체. 대상 폴더에만 있던 항목도 제거 |
| Merge | 실제 디렉터리끼리만 가능. 대상 전용 항목은 유지하고 하위 충돌은 재판단 |
| Skip | 현재 항목 전체를 건너뛰며 원본과 대상 유지 |
| Cancel | 남은 작업 중단. 완료된 작업은 되돌리지 않음 |
| 전체 충돌 적용 | 현재 작업의 같은 원본/대상 유형에만 적용. 폴더 Merge 정책을 파일 Replace로 바꾸지 않음 |
| 사전 검사·재검증 | 경로, 기본 접근 권한, 유형, 자기 복사·하위 복사 검사. 선택 후와 교체 직전 재검증 |
| 진행·결과 | 발견한 충돌 번호와 완료/건너뛰기 수, 취소·오류 상태 표시 |
| 복사·이동 연동 | 기존 `p/v` 및 Ctrl 키 조합 유지. 다른 인스턴스의 NUL 구분 선택 파일도 지원 |

일반 파일 크기는 B·KiB·MiB 단위로 표시하고, 폴더 등 그 외 유형의 크기는 `--`로 표시한다. 전체 충돌 수를 미리 계산하지 않고 발견 순서대로 `conflict #N`을 표시한다. 완료 수는 설치된 엔트리 작업 수이며, 충돌 없는 폴더 트리 하나를 복사하면 1로 센다.

## 구조와 주요 함수

| 파일 / 함수 | 역할 |
| --- | --- |
| `src/nnn.h` / `bindings[]` | 기존 키를 `SEL_CP`, `SEL_MV` 액션에 연결. 기존 바인딩은 수정하지 않음 |
| `src/nnn.c` / `browse()` | 입력 액션 처리, 선택 확정, 작업 호출, 작업 후 목록 갱신 |
| `src/nnn.c` / `cpmvrm_selection()` | p/v 요청을 새 어댑터로 전달. 삭제 및 w 작업은 기존 경로 유지 |
| `src/conflict.h` / `ConflictItem` | 원본·대상 경로, stat 메타데이터, 이동 여부, 병합 가능 여부, 진행 정보 |
| `src/conflict.h` / `Decision` | 선택 액션과 `apply_all` 전달 |
| `src/conflict.h` / `cm_context` | UI 콜백, 취소 콜백, 유형별 정책, 완료·건너뛰기 수, 오류 경로 보관 |
| `src/conflict-ui.h` / `conflict_selection()` | NUL 선택 파일 읽기, 엔진 호출, 재시도할 선택 목록 갱신, 결과 표시 |
| `src/conflict-ui.h` / `cm_dialog()` | 비교 창, 버튼 이동, 대치 추가 확인, 전체 적용 및 resize 처리 |
| `src/conflict-ui.h` / `cm_result_key()` | 완료 창에서 신호로 중단된 입력을 재시도. 다음 키가 탐색기 액션으로 새는 것을 방지 |
| `src/conflict.c` / `cm_transfer()` | 한 선택 루트의 목적지 구성, 경로·권한·자기 복사 검사 |
| `src/conflict.c` / `cm_entry()` | lstat 충돌 탐지, 정책 선택, Skip/Cancel, 재귀 Merge |
| `src/conflict.c` / `cm_install()` | 동일 파일시스템 단순 이동은 rename. 그 외는 staging, 재검증, 교체, 원본 정리 |
| `src/conflict.c` / `cm_copy()` | read/write/fsync 기반 파일 복사, 디렉터리 재귀, 심볼릭 링크 자체 복제 |
| `src/conflict.c` / `cm_revalidate()` | 장치·inode·모드·크기·초/나노초 수정 및 변경 시각 비교 |
| `src/conflict.c` / `cm_remove()` | 완료된 이동 원본 또는 명시적으로 교체한 대상의 정리. 링크 대상은 순회하지 않음 |
| `Makefile` | 엔진 추가 링크 및 `test-conflict` 타깃 |

전체 흐름:

```text
키 입력 -> nextsel() -> browse()의 SEL_CP / SEL_MV
  -> endselection(TRUE): 목록 모드 경로를 실제 원본으로 정규화
  -> cpmvrm_selection() -> conflict_selection()
  -> cm_transfer(): 루트별 사전 검사
  -> cm_entry(): 충돌 없으면 설치, 충돌이면 정책/UI
       Replace -> cm_install()
       Merge   -> 각 하위 항목에 cm_entry() 재호출
       Skip    -> 건너뛰기 기록
       Cancel  -> 이후 선택 루트 실행 중단
  -> 남은 선택 목록 갱신 -> 결과 창 -> browse() 목록 재표시
```

엔진은 curses나 전역 nnn 상태를 참조하지 않는다. 테스트에서는 `decide` 콜백으로 정해진 선택을 주입한다. UI는 콜백으로 `Decision`을 반환하므로 엔진과 화면을 분리해 검증할 수 있다.

## 파일 작업과 오류 처리

- regular file은 `O_NOFOLLOW`로 열어 원본 링크 바꿔치기를 줄이고, 부분 write와 EINTR를 처리한다.
- 디렉터리는 재귀 복사하고 심볼릭 링크는 `readlink`/`symlink`로 링크 자체를 복제한다. FIFO·장치 등 특수 원본은 지원하지 않고 오류로 중단한다.
- 복사는 대상 부모 아래 `.nnn-copy-XXXXXX/new`에 먼저 완성한다. 복사 실패나 staging 중 Ctrl-C가 발생하면 기존 대상을 교체하지 않는다.
- 기존 대상을 임시 디렉터리의 `old`로 옮긴 뒤 `new`를 최종 이름으로 rename한다. 최종 rename이 실패하면 old 복구를 시도한다. 복구 실패 시 백업 위치를 오류 경로로 남긴다.
- 기존 대상 정리는 새 대상 설치 후에 한다. 정리 실패 시 오류를 표시하며, 잔여 `.nnn-copy-*`에 이전 대상이 남을 수 있다. 경로를 확인하기 전 수동 삭제하지 않는다.
- 동일 파일시스템의 파일·링크 이동과 충돌 없는 디렉터리 이동은 rename으로 inode를 유지한다. 디렉터리 대상 교체 및 EXDEV 이동은 복사 성공 뒤 원본을 삭제한다. 원본 삭제가 실패하면 새 대상과 원본 일부가 함께 남을 수 있으며, 오류와 부분 완료를 표시한다.
- 취소/건너뛰기/오류 시 완료된 선택 루트는 빼고 남은 루트만 유지한다. 병합 중 일부만 완료된 폴더는 루트 선택을 유지하므로 재시도에서 이미 복사한 하위 항목에 다시 충돌 창이 뜰 수 있다.
- 전체 배치 롤백이나 전원 장애 트랜잭션은 제공하지 않는다. 이는 제안서의 취소 정의와 일치한다.

## 빌드와 검증

```sh
make
make test-conflict
NNN_TEST_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  python3 misc/test/test-conflict.py
```

C11 컴파일러, make, ncurses, pthread가 필요하다. 기본 `O_NORL=1`이라 readline은 선택 사항이다. `pkg-config`가 없을 때는 기존 Makefile의 `-lncurses` 대체 경로를 사용한다. 테스트에는 Python 3가 추가로 필요하다.

- 엔진: 대치/병합/건너뛰기/중간 취소, 이동, 정책 범위, 유형 불일치, 권한, 심볼릭 링크, hardlink 자기 복사, 하위/상위 경로, 이름 특수 문자, 메타데이터, 대상 변경, 실패 시 원본·대상 보존을 검증한다.
- UI: 실제 nnn을 pseudo-terminal에서 실행해 p/v 연동, 대치 확인, 중첩 병합, 기본 취소, Esc/Ctrl-C, Tab/화살표, 전체 적용, 권한 오류, 선택 유지, 창 크기 변경을 검증한다. resize 회귀 검사는 물리 화면 버퍼 전체에서 이전 창 잔상과 작은 창 안내의 위치도 확인한다.
- 기존 회귀: `test-listing-selection.py`로 목록 모드의 특수문자 경로 정규화를 확인한다.
- GitHub CI에는 Ubuntu/macOS 테스트 및 엔진 sanitizer 검증 작업을 추가했다. 아래 로컬 검증 결과와 원격 CI 결과는 구분하며, 원격 결과는 GitHub Actions에서 확인한다.
- 로컬 검사 결과와 환경별 미실행 항목은 `VALIDATION.md`에 기록한다.

## 확인된 한계

1. 네이티브 복사와 fallback 이동은 기본 rwx 모드·atime/mtime을 보존한다. setuid/setgid 비트는 복사하지 않으며 소유권, ACL, 확장 속성, hardlink 관계, sparse 배치 및 특수 파일 복제는 지원하지 않는다.
2. 원본/대상 경로의 동시 변경은 결정 후·설치 전 재검증으로 상당 부분 감지하지만, 경로 기반 POSIX 연산 사이의 TOCTOU를 완전히 제거하지는 않는다. 적대적인 동시 변경 환경이나 crash recovery까지 보장하는 구현은 아니다.
3. staging에 원본 크기만큼 추가 공간이 필요하다. 파일 내용은 메모리 64 KiB 버퍼로 복사하며 재귀 깊이는 128로 제한한다.
4. 일반 파일 복사는 UI를 동기적으로 점유한다. 실행 중 중단에는 Ctrl-C를 사용한다. Esc는 충돌 창에서 남은 작업을 취소한다.
5. `w`의 copy/move-and-rename과 외부 플러그인, 이름 변경 복제는 이 엔진을 거치지 않는다. `-r`의 cpg/mvg 진행 표시도 새 p/v 경로에는 적용되지 않는다.
6. 읽기 전용 디렉터리의 rename·삭제 권한은 OS별로 다를 수 있다. 권한 오류를 성공으로 처리하지 않고 기존 데이터 보존 여부를 검증한다.
7. 긴 경로는 앞부분을 `...`로 줄여 파일명 끝을 보존한다. 제어 문자는 이스케이프하며, 한글처럼 여러 터미널 칸을 차지하는 문자는 표시 폭에 맞춰 자른다. 엔진은 화면 문자열이 아닌 전체 경로로 작업한다.

## 과제 시연 순서

다음은 개인 파일과 분리된 데모 디렉터리를 만든다.

```sh
demo=$(mktemp -d)
mkdir -p "$demo/source/docs" "$demo/target/docs"
printf 'new\n' > "$demo/source/docs/report.txt"
printf 'old\n' > "$demo/target/docs/report.txt"
printf 'keep\n' > "$demo/target/docs/target-only.txt"
./nnn "$demo/source"
```

1. `docs`를 Space로 선택한다. `h`, `j/l` 등의 기본 탐색 키로 sibling `target`에 들어간다.
2. `p`를 눌러 디렉터리 비교 화면을 보여준다.
3. Merge를 고른 뒤 하위 `report.txt`의 Replace 또는 Skip을 시연한다. target-only 파일이 유지됨을 확인한다.
4. 다시 준비한 데모에서 Replace를 선택해 추가 Y 확인과 target-only 제거를 보여준다.
5. Skip 및 Cancel 뒤 원본·대상을 확인한다. 이동은 v로 별도 시연한다.
6. `make test-conflict` 결과와 핵심 함수 흐름을 설명한다. 사용자/팀원이 실제 수행한 커밋·리뷰만 협업 증빙으로 사용한다.
