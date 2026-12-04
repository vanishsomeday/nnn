# nnn Conflict Manager 테스트 전체 목록과 개발 이슈 기록

작성일: 2026-12-04 (Asia/Seoul).
발표용 요약: [STORYBOARD_KO.md](STORYBOARD_KO.md).
이 문서는 현재 대화에서 수행하거나 결과를 확인한 검사를 보존한다. 새 기능을 구현하거나 새로운 검사 결과를 만든 문서가 아니다.

## 1. 결과를 읽는 기준

| 구분 | 결과 | 증거의 범위 |
| --- | --- | --- |
| 사용자 주요 수동 검사 | 최종 20개 통과 | 각 단계의 기대 결과 안내 후 사용자가 성공 보고. 마지막 resize 항목은 사진으로 실패와 재검사 성공 확인 |
| 핵심 자동 검사 | 62개 메서드 중 61개 통과, 1개 skip | 엔진 36, UI 16, 기존 선택 목록 10. 서브테스트나 재실행 횟수로 부풀리지 않음 |
| 별도 기존 fish 검사 | 3개 skip | fish 미설치, 핵심 자동 62개에서 제외 |
| 빌드·분석·명령 검사 | 아래 별도 목록 | 자동 메서드 개수와 합산하지 않음 |
| 선택 패치 적용 검사 | 3개 개별 dry-run 통과, restorepreview 실패 | 수정 전 기준 소스에서도 같은 실패 확인. 전체 조합 빌드 결과가 아님 |

수동 20개와 자동 61개는 검증 대상이 겹친다. ‘서로 다른 81개 기능 통과’, ‘모든 테스트 통과’, ‘코드 커버리지 100%’라고 표현하면 안 된다. 최초 제시한 수동 체크리스트 39항목과 실제 단계별 진행 20개도 구분한다.

## 2. 실제 수동 검사 진행 방식

1. `mktemp -d /tmp/nnn-…`로 개인 파일과 분리된 임시 폴더를 준비했다.
2. 원본은 NEW, 대상은 OLD로 구분했다. 폴더 병합에는 대상에만 있는 KEEP 파일을 추가했다.
3. nnn에서 Space로 선택하고, 대상에 이동한 뒤 p 또는 v로 실행했다.
4. 창의 선택 결과와 실제 파일 내용을 확인했다. 이동은 원본 삭제 여부도 확인했다.
5. 한 시나리오씩 안내하고 사용자가 `성공` 또는 `done`으로 결과를 보고했다.
6. 마지막 resize 검사에서 사용자 사진으로 결함을 확인했다. 수정과 회귀 검사 추가 뒤 같은 항목을 재검사해 성공을 확인했다.

공통 키 흐름은 `Space → 왼쪽 → 아래쪽 → 오른쪽 → p/v`였다. 이는 테스트 폴더가 source와 target 두 개이고 커서 위치가 안내대로라는 조건에서 사용한 순서다. 일반 파일 탐색에서 항상 같은 키 순서로 대상 폴더에 도달하는 것은 아니다.

## 3. 사용자 수동 검사 20개

최종 결과는 사용자 보고 기준이다. M20은 제공된 수정 전·후 스크린샷으로도 확인했다.

| ID | 검사 | 준비와 조작 | 성공 기준과 확인 방법 | 최종 결과 |
| --- | --- | --- | --- | --- |
| M01 | 파일 복사·대치 | DEMO의 source/report=NEW, target/report=OLD. p, R 선택, Enter, Y | 충돌 비교 창과 대치 추가 확인이 나오고 대상 `cat`이 NEW | 통과 |
| M02 | 복사 건너뛰기 | 대상 report를 OLD로 다시 설정. p, S, Enter | 대상 `cat`이 OLD 유지 | 통과 |
| M03 | 복사 취소 | 같은 report 충돌에서 Esc | Cancelled 메시지, 대상 OLD 유지 | 통과 |
| M04 | 파일 이동·대치 | 같은 report를 v, R, Enter, Y | 대상 NEW, `[ ! -e source/report.txt ]`로 원본 없음 확인 | 통과 |
| M05 | 폴더 복사·병합 | MERGE/docs/common은 NEW와 OLD, 대상 전용 keep=KEEP. docs p, M, Enter, 하위 common R, Enter, Y | common=NEW, keep=KEEP | 통과 |
| M06 | 폴더 전체 대치 | M05의 원본 docs를 다시 p, R, Enter, Y | common=NEW, 대상 전용 keep는 없음 | 통과 |
| M07 | 여러 파일 전체 적용 | MULTI에 a/b 두 충돌. a키로 모두 선택, p, Space 체크, R, Enter, Y | 충돌 확인 한 번 후 대상 a=NEW A, b=NEW B | 통과 |
| M08 | 같은 경로 자기 복사 차단 | MULTI/source의 a 선택, 경로 이동 없이 p | 오류 표시, 원본 a/b 내용 유지 | 통과 |
| M09 | 배치 중간 취소 | 대상 a/b를 OLD로 재설정. 모두 선택, 첫 충돌 R, Enter, Y, 다음 충돌 Esc | 대상 a=NEW A, b=OLD B. 완료된 a는 유지 | 통과 |
| M10 | 파일 이동 중 건너뛰기 | MULTI/source의 a 선택, target에서 v, S, Enter | 원본과 대상 모두 존재하고 내용 NEW A 유지 | 통과, 아래 판정 한계 참조 |
| M11 | 자기 하위 폴더 복사 차단 | DEEP/docs/sub와 docs/original=KEEP. docs 선택 후 docs/sub에서 p | 오류 표시, original=KEEP, sub/docs가 생성되지 않음 | 통과 |
| M12 | 원본 읽기 권한 오류 | PERM의 source/report를 chmod 000, p. 이후 chmod 600으로 복원 | Permission denied, 원본 NEW와 대상 OLD 유지 | 통과 |
| M13 | 대상 쓰기 권한 오류 | PERM/target을 chmod 500, p. 이후 chmod 700으로 복원 | Permission denied, 원본 NEW와 대상 OLD 유지 | 통과 |
| M14 | 심볼릭 링크 자체 복사 | LINK/original=KEEP, source/link는 original의 symlink. p | `[ -L target/link.txt ]` 참, original=KEEP | 통과 |
| M15 | 한글·공백 파일명 | NAME의 `한글 보고서.txt` 원본 NEW/대상 OLD. p, R, Enter, Y | 이름 표시가 깨지지 않고 원본·대상 cat 모두 NEW | 통과 |
| M16 | 폴더 이동·병합 | MOVE/docs/common NEW/OLD, 대상 keep=KEEP. v, M, Enter, 하위 R, Enter, Y | 대상 common=NEW, keep=KEEP, 원본 docs 없음 | 통과 |
| M17 | 이동·병합 중 하위 파일 Skip | SKIPMOVE/docs/report NEW/OLD. v, 폴더 M, Enter, 하위 S, Enter | 원본 report=NEW, 대상 report=OLD. 원본 폴더 유지 | 통과 |
| M18 | 전체 적용 정책 초기화 | RESET/report NEW/OLD. 첫 p에서 Space 체크 후 S, Enter. 결과를 닫고 같은 프로세스에서 다시 p | 두 번째 작업에서 충돌 창을 다시 묻고 체크가 `[ ]` | 통과 |
| M19 | Ctrl-C 취소와 정상 복귀 | RESET/report 충돌 창에서 Control-C, 결과에서 Enter, q | 정상 복귀·종료, 원본 NEW와 대상 OLD 유지 | 통과 |
| M20 | 창 축소·확대와 복귀 | RESET 충돌 창에서 창을 작게 만든 후 여러 크기로 확대 | 작은 창 안내가 읽히고, 확대 후 이전 테두리 없이 충돌 창 복귀 | 최초 실패, 수정 후 재검사 통과 |

### 판정 범위와 한계

- M01~M19는 사용자가 성공을 보고했다. 모든 터미널 출력의 원본 로그나 캡처가 남은 것은 아니다.
- M10은 원본과 대상 내용이 이미 NEW A로 같았다. 원본이 남는다는 검사는 분명하지만 대상이 바뀌지 않았는지 구별하는 힘은 약하다. 원본 NEW/대상 OLD인 자동 `test_skip`, `test_skip_move_preserves_source`와 수동 M17이 이를 보완한다. 추가로 다른 내용으로 재검사한 것으로 쓰지 않는다.
- M20의 ‘재검사 통과’는 20개 중 마지막 항목을 다시 확인한 것이다. 별도 21번째 성공으로 세지 않는다.
- 처음 체크리스트에 있었지만 실제 수행을 확인하지 않은 디렉터리/파일 유형 불일치, 모든 키 조합, 모든 특수문자 조합 등을 수동 통과로 소급하지 않는다. 일부는 자동 검사에서만 확인했다.

### M20의 관찰 시각과 이미지

| 시각 (2026-12-04, KST) | 화면 | 관찰 | 저장 파일 |
| --- | --- | --- | --- |
| 21:28:47 | 223x61 | 이전 테두리가 겹쳐 남음 | [before-01](assets/before-01-ghost-large.png) |
| 21:28:51 | 131x36 | 크기 변경 뒤 다중 테두리 | [before-02](assets/before-02-ghost-medium.png) |
| 21:28:56 | 60x11 | 작은 화면 안내가 한 글자만 보임 | [before-03](assets/before-03-small-clipped.png) |
| 21:29:04 | 191x48 | 확대 후에도 잔상 유지 | [before-04](assets/before-04-ghost-expanded.png) |
| 21:29:07 | 191x48 | 취소 메시지 뒤에 안내 잔여 | [before-05](assets/before-05-cancel-residue.png) |
| 21:33:40 | 85x16 | 첫 행에 확대 안내 정상 출력 | [after-01](assets/after-01-small-notice.png) |
| 21:33:43 | 108x29 | 잔상 없는 충돌 창 | [after-02](assets/after-02-dialog-medium.png) |
| 21:33:47 | 176x56 | 큰 화면으로 확대 후 정상 창 | [after-03](assets/after-03-dialog-large.png) |

크기는 스크린샷의 터미널 제목에 표시된 열×행이다. 동일 크기에서 촬영한 정량 비교가 아니며, 수정 전후 동작을 보여주는 실제 증거다. 원본 PNG를 그대로 복사했다. 출처와 해시는 [SCREENSHOT_MANIFEST.json](SCREENSHOT_MANIFEST.json)에 있다.

## 4. 자동 검사 전체 목록

아래 표의 한 행은 테스트 메서드 한 개다. 일부 메서드는 여러 파일명이나 유형을 서브테스트로 반복하지만 행 수를 늘리지 않는다. 테스트를 여러 번 실행한 횟수도 개수에 더하지 않는다. 결과는 이 대화에서 확인한 최종 로컬 실행 기준이며 새로 실행한 로그인 것처럼 표현하지 않는다.

### 4.1 엔진

소스: [test-conflict.py](../../misc/test/test-conflict.py).

| ID | 확인 내용 | 테스트 메서드 | 결과 |
| --- | --- | --- | --- |
| E01 | 충돌 없는 복사와 원본 유지 | `test_copy_without_conflict` | 통과 |
| E02 | 파일 대치와 새 내용 확인 | `test_file_replace` | 통과 |
| E03 | 이동 Skip에서 원본과 기존 대상 유지 | `test_skip` | 통과 |
| E04 | 중간 취소 시 완료 항목 유지·이후 항목 미실행 | `test_cancel_preserves_completed` | 통과 |
| E05 | 폴더 Replace에서 대상 전용 항목 제거 | `test_directory_replace_removes_target_only` | 통과 |
| E06 | 중첩 Merge·하위 재판단·대상 전용 항목 유지 | `test_merge_recurses_and_keeps_target_only` | 통과 |
| E07 | 충돌 파일 이동·원본 제거 | `test_move_file` | 통과 |
| E08 | 일반 동일 파일시스템 이동의 inode 유지 | `test_plain_move_preserves_inode` | 통과 |
| E09 | 읽기 권한 없는 파일도 rename 이동 | `test_move_unreadable_file_uses_rename` | 통과 |
| E10 | EXDEV 주입 시 복사 후 원본 삭제 | `test_exdev_fallback_with_injected_rename` | 통과 |
| E11 | 실제 다른 파일시스템으로 이동 | `test_cross_filesystem_move` | skip: 실제 별도 파일시스템 환경 없음 |
| E12 | 읽기 전용 대상의 OS별 성공 또는 실패 시 데이터 보존 | `test_readonly_directory_preserves_data_on_permission_failure` | 통과 |
| E13 | 판단 중 대상 부모의 심볼릭 링크 교체 거부 | `test_decision_parent_symlink_swap_is_rejected` | 통과 |
| E14 | 폴더 이동·병합 후 빈 원본 폴더 제거 | `test_move_merge_removes_empty_source` | 통과 |
| E15 | 이동·병합에서 Skip한 원본 유지 | `test_move_merge_skip_keeps_source` | 통과 |
| E16 | 동일 유형 Replace 전체 적용 | `test_apply_all_replace` | 통과 |
| E17 | 폴더 Merge 전체 적용과 파일 정책 분리 | `test_apply_all_merge_does_not_replace_files` | 통과 |
| E18 | 파일끼리 Merge 요청 거부 | `test_invalid_file_merge_rejected` | 통과 |
| E19 | 파일/디렉터리 유형 불일치 양방향 대치 | `test_type_mismatch_replace` | 통과 |
| E20 | 원본 symlink 자체 복사 | `test_source_symlink_not_followed` | 통과 |
| E21 | 끊어진 대상 링크도 충돌로 판단 | `test_dangling_target_symlink_is_conflict` | 통과 |
| E22 | 디렉터리를 가리키는 링크를 Merge 대상으로 따라가지 않음 | `test_directory_symlink_target_not_merged` | 통과 |
| E23 | 자기 자신·같은 inode hardlink 복사 거부 | `test_self_and_hardlink_rejected` | 통과 |
| E24 | 자기 하위 폴더로의 복사 거부 | `test_descendant_rejected` | 통과 |
| E25 | 원본을 포함한 상위 대상 교체 거부 | `test_ancestor_replacement_rejected` | 통과 |
| E26 | 선택 중 대상 내용 변경 재검증 | `test_target_changed_during_decision` | 통과 |
| E27 | FIFO 등 특수 원본을 대기 없이 거부 | `test_special_file_rejected_without_blocking` | 통과 |
| E28 | 재귀 복사 중 실패 시 양쪽 데이터 보존과 staging 정리 | `test_failed_recursive_copy_preserves_both_sides` | 통과 |
| E29 | staging 생성 실패 시 소유하지 않은 경로 보존 | `test_failed_staging_never_cleans_unowned_path` | 통과 |
| E30 | 최종 교체 실패 시 기존 대상 복원 | `test_failed_commit_restores_old_target` | 통과 |
| E31 | 복원까지 실패하면 이전 대상 백업 유지 | `test_failed_rollback_keeps_recoverable_backup` | 통과 |
| E32 | 공백·따옴표·줄바꿈·한글·셸 문자 이름을 그대로 처리 | `test_literal_filenames` | 통과 |
| E33 | 기본 권한·mtime·빈 폴더 보존 | `test_metadata_and_empty_directory` | 통과 |
| E34 | 실행 전 interrupt에서 무변경 취소 | `test_interrupt_before_work` | 통과 |
| E35 | 읽기 권한 오류와 대상 보존 | `test_unreadable_source` | 통과 |
| E36 | 쓰기 권한 오류와 대상 미생성 | `test_unwritable_destination` | 통과 |

### 4.2 실제 터미널 UI

소스: [test-conflict-ui.py](../../misc/test/test-conflict-ui.py).

| ID | 확인 내용 | 테스트 메서드 | 결과 |
| --- | --- | --- | --- |
| U01 | 실제 p 연동·비교 정보·추가 Y 확인·선택 비우기 | `test_replace_requires_confirmation` | 통과 |
| U02 | 초기 Enter의 기본 동작이 취소 | `test_enter_defaults_to_cancel` | 통과 |
| U03 | 실제 v의 Skip에서 원본·대상 유지 | `test_skip_move_preserves_source` | 통과 |
| U04 | 폴더 Merge 뒤 하위 파일 Replace | `test_merge_then_nested_replace` | 통과 |
| U05 | 여러 파일 Skip 전체 적용 | `test_apply_all_skip` | 통과 |
| U06 | Esc 취소 | `test_escape_cancels` | 통과 |
| U07 | Tab 선택 및 v Replace | `test_tab_selection_and_move_replace` | 통과 |
| U08 | 왼쪽 화살표로 Skip 선택 | `test_arrow_selection_skip` | 통과 |
| U09 | 중간 취소 후 완료 루트 선택 해제·미완료 유지 | `test_cancel_removes_completed_roots_from_selection` | 통과 |
| U10 | 권한 오류 표시와 선택 유지 | `test_permission_failure_retains_selection` | 통과 |
| U11 | SIGINT 취소 후 확인키·종료 정상 동작 | `test_sigint_cancels_dialog` | 통과 |
| U12 | 작은 크기에서 시작 후 확대 복귀 | `test_small_terminal_and_resize` | 통과 |
| U13 | 최소 64x19에서 선택·실행 | `test_minimum_terminal_size` | 통과 |
| U14 | 줄바꿈 파일명을 ^J로 표시하고 실제 경로 정상 처리 | `test_control_character_filename_is_escaped` | 통과 |
| U15 | 여러 크기로 연속 변경 후 현재 창 외부 잔상·취소 후 잔여 검사 | `test_repeated_resize_removes_old_windows` | 통과 |
| U16 | 충돌 창 축소 시 첫 행 안내·빈 배경·확대 복귀의 물리 화면 검사 | `test_shrink_from_dialog_shows_complete_clean_notice` | 통과 |

### 4.3 기존 선택 목록 회귀

소스: [test-listing-selection.py](../../misc/test/test-listing-selection.py).

| ID | 확인 내용 | 테스트 메서드 | 결과 |
| --- | --- | --- | --- |
| R01 | 특수문자·중국어·셸 문자 경로의 목록 정규화 | `test_literal_directory_names` | 통과 |
| R02 | 다중·중첩 경로의 정규화 | `test_multiple_and_nested_paths` | 통과 |
| R03 | 이름의 줄바꿈과 슬래시를 레코드 구분자로 오해하지 않음 | `test_newline_followed_by_slash_is_not_a_separator` | 통과 |
| R04 | 경로 확장이 기존 버퍼 크기를 넘을 때 재할당 | `test_expansion_beyond_original_allocation` | 통과 |
| R05 | 반복 정규화 결과 유지 | `test_repeated_normalization` | 통과 |
| R06 | 접두사가 비슷한 형제 경로는 변경하지 않음 | `test_sibling_prefix_is_unchanged` | 통과 |
| R07 | 목록 루트 자체의 원본 경로 변환 | `test_listing_directory_itself` | 통과 |
| R08 | 루트 경로의 기존 직렬화 규약 유지 | `test_root_prefix_preserves_existing_serialization` | 통과 |
| R09 | 선택 모드를 종료하지 않는 요청 처리 | `test_selection_mode_is_preserved_when_requested` | 통과 |
| R10 | 일반 선택 목록 무변경 | `test_non_listing_selection_is_unchanged` | 통과 |

## 5. 별도 빌드·분석·명령 검사

| ID | 실행 또는 검사 | 확인 결과 | 해석 |
| --- | --- | --- | --- |
| B01 | 기본 `make` | 빌드 성공 | pkg-config 없이 기존 ncurses fallback 사용 |
| B02 | `-O3 -Wall -Wextra -Wshadow -Werror` | 빌드 성공 | 컴파일 경고를 오류로 취급한 기본 구성 |
| B03 | `O_NORL=0`, `-O1 -Werror` | 빌드 성공 | readline 링크 구성 |
| B04 | `O_NOMOUSE=1 O_NOSSN=1 O_NOFIFO=1 O_NOLC=1` | 빌드 성공 | 축소 구성. 모든 옵션 조합 검증은 아님 |
| B05 | 엔진 ASan + UBSan 실행 | 35개 통과, 실제 다른 FS 1개 skip, 진단 없음 | 엔진 메모리·UB 검사. UI 전체의 sanitizer 검증으로 확대 해석하지 않음 |
| B06 | `clang --analyze` 엔진 | 최종 진단 없음 | 초기 errno 처리·dead store 지적을 보완한 후 확인 |
| B07 | 외부 `-D_XOPEN_SOURCE=600 -D_DEFAULT_SOURCE` | 엔진 컴파일 성공 | feature macro 충돌 확인. Linux에서 실제 실행한 결과는 아님 |
| B08 | `./nnn -K` | 출력 없이 종료 코드 0 | 키 충돌 검사 |
| B09 | `./nnn -V`, 초기 `./nnn -h` | 버전 5.3, 도움말 정상 | 기본 실행 검사 |
| B10 | 초기 PTY 진입·이동·상위 복귀 | 동작 확인 | 이후 전체 UI 자동 검사와 구분 |
| B11 | `NNN_OPTS='gz' ./nnn -V` | 충돌 옵션을 실패 코드로 거부 | 초기 옵션 회귀 확인 |
| B12 | `git diff --check` | 통과 | 공백 오류 검사. 기능 검사와 구분 |
| B13 | 최초 기능 커밋 push 후 원격 SHA 조회 | master가 b56d5cd1과 일치 | 게시 확인. 이후 resize 수정까지 게시됐다는 의미는 아님 |

재현 명령:

```sh
cd "/Users/vanish/Documents/ChatGPT/오픈소스/nnn"
make test-conflict
NNN_TEST_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  python3 misc/test/test-conflict.py
./nnn -K
./nnn -V
git diff --check
```

기존 fish 검사:

| ID | 메서드 | 결과 |
| --- | --- | --- |
| F01 | `test_paths` | fish 미설치로 skip |
| F02 | `test_missing_directory_does_not_change_directory` | fish 미설치로 skip |
| F03 | `test_no_lastd_does_not_change_directory` | fish 미설치로 skip |

기존 선택 패치의 개별 적용 검사:

| 패치 | 결과 | 주의 |
| --- | --- | --- |
| colemak | dry-run 통과 | 컴파일 및 모든 조합 통과를 뜻하지 않음 |
| gitstatus | dry-run 통과 | 기존 줄 번호 경고 있음 |
| namefirst | dry-run 통과 | 개별 적용만 확인 |
| restorepreview | 21개 hunk 중 9번 실패 | 수정 전 기준 소스에서도 같은 실패 |

미실행: 실제 Linux 실행, 실제 다른 파일시스템 이동, 원격 CI 결과 확인, 모든 선택 패치 조합 빌드, clang-tidy, cppcheck, plugin shellcheck. EXDEV 오류 주입 성공과 실제 볼륨 간 실행은 구분한다.

## 6. 개발 과정과 이슈 해결 기록

### I01. 이전 대화에 구체적인 기능 명세가 없었다

- 분류: 요구사항 확인 과정.
- 확인: 처음 읽은 이전 대화에는 ‘프로젝트 구현’ 요청만 있었고, 사용자 포크에는 개선 이슈·PR이 없었다.
- 대응: 임의 기능을 확정하지 않고 확인 가능한 원본 구조를 분석했다. 이후 사용자의 충돌 UI 설명과 제안서로 Copy/Move, Replace/Merge/Skip/Cancel, 비교 정보, 전체 적용 범위를 확정했다.
- 발표 의미: 초반에는 기능을 추측하기보다 명세와 실제 코드의 접점을 확인했다.

### I02. 작업 경로와 네트워크 접근 때문에 초기 로컬 확인에 제약이 있었다

- 분류: 작업 환경.
- 확인: 최초 지정 위치에 저장소가 없었고 일반 실행 경로의 clone은 DNS 오류로 실패했다.
- 대응: 연결된 GitHub에서 사용자 포크를 확인하고, 허용된 접근으로 실제 작업 경로에 clone했다. 새 checkout은 깨끗한 상태였다.
- 범위: 사용자의 다른 checkout에 있는 미커밋 변경사항까지 확인했다고 주장하지 않는다.

### I03. pkg-config 경고와 ‘Nothing to be done’이 빌드 실패처럼 보였다

- 분류: 환경 메시지 해석, 제품 결함 아님.
- 확인: pkg-config 미설치 경고가 있었지만 Makefile이 `-lncurses` 대체 경로로 빌드했다. 사용자의 make에는 이미 최신 실행 파일이 있어 다시 만들 것이 없다는 메시지가 나왔다.
- 대응: 재설치를 반복시키지 않고 정상 빌드 상태를 설명하고 `./nnn`으로 실행하도록 안내했다.
- 배운 점: 경고 문구와 실제 종료 코드·빌드 결과를 구분한다.

### I04. macOS 헤더와 feature macro 때문에 최초 엄격 빌드가 실패했다

- 분류: 개발 중 호환성 결함.
- 확인: stat 시간 필드, O_NOFOLLOW, mkdtemp 선언 등이 노출되지 않는 오류가 발생했다.
- 대응: Darwin 기능 노출과 POSIX/XOPEN macro 조건을 정리하고 플랫폼별 시간 필드를 사용했다. 낮은 XOPEN 값이 외부에서 전달되는 경우도 충돌 없이 처리했다.
- 검증: 기본 -Werror, readline·축소 구성, 외부 XOPEN 플래그 컴파일 통과. Linux에서 실행 검증한 것과는 구분한다.

### I05. 최초 UI 검사에는 테스트 도구 자체의 문제가 있었다

- 분류: 검사 코드의 오류.
- 확인: 선택을 비우면 파일이 삭제된다고 가정했지만 기존 nnn은 파일 길이를 0으로 만들었다. PTY 출력을 읽지 않고 종료만 기다리면 테스트가 시간 초과했다. 작은 창에서는 경로가 축약되므로 전체 경로 문자열 대기도 실패했다.
- 대응: 실제 선택 파일 규약에 맞게 빈 내용을 확인하고, 종료 과정의 PTY 출력을 계속 읽었다. 시작 화면 확인도 축약 가능한 경로와 구분했다.
- 발표 시 구분: 이 오류들을 파일 복사 엔진의 데이터 손실이나 실제 프로그램 종료 실패로 제시하지 않는다.

### I06. Ctrl-C 뒤 확인 키가 탐색기 동작으로 넘어갈 수 있었다

- 분류: UI 입력 처리 결함.
- 확인: 신호로 중단된 입력이 ERR로 바로 반환되면서 결과 메시지 대기가 끝나고, 다음 키가 탐색기 동작으로 처리될 수 있었다.
- 대응: `cm_result_key()`에서 ERR·resize 입력을 다시 기다리고 작업의 interrupt 상태를 정리했다.
- 검증: 실제 UI SIGINT 취소·복귀 검사와 사용자 M19 통과. 파일 삭제 사고가 발생했다는 기록은 없다.

### I07. 읽을 수 없는 파일도 동일 파일시스템에서는 이동할 수 있다

- 분류: 파일 작업 동작 보완.
- 확인: 이동을 복사와 동일하게 읽기 권한으로만 판단하면 원래 rename으로 가능한 작업까지 막을 수 있었다.
- 대응: 가능한 동일 파일시스템 이동은 rename 경로를 사용하고, EXDEV 등 필요한 경우에만 복사 후 원본을 정리한다.
- 검증: 읽기 권한 없는 파일 이동과 inode 보존, EXDEV 주입 fallback 검사 통과.

### I08. staging 생성 실패 후 정리 범위를 제한했다

- 분류: 코드 검토로 발견한 실패 경로 보완.
- 확인: 임시 디렉터리 생성에 실패했는데도 후보 경로를 정리하면 소유하지 않은 경로를 건드릴 수 있었다.
- 대응: 실제 생성 성공 여부를 별도 기록해 자신이 만든 staging만 정리한다. 교체 실패 시 복구하고, 복구도 실패하면 백업을 남겨 경로를 보고한다.
- 검증: `test_failed_staging_never_cleans_unowned_path`, `test_failed_commit_restores_old_target`, `test_failed_rollback_keeps_recoverable_backup` 통과.
- 사실 범위: 실제 사용자 파일이 삭제된 사고가 있었다는 뜻은 아니다. 오류 주입으로 위험한 분기를 확인했다.

### I09. 읽기 전용 디렉터리의 처리 결과가 OS 권한 규칙에 따라 달랐다

- 분류: 플랫폼별 파일시스템 동작.
- 확인: macOS에서는 읽기 전용 디렉터리의 부모가 바뀌는 rename이 권한 오류를 낼 수 있었다.
- 대응: 무조건 성공을 기대하는 검사를 수정하고, 성공했을 때의 새 내용 또는 실패했을 때의 기존 데이터 보존을 검사했다. 원본 권한을 무작정 바꾸어 강행하지 않았다.
- 검증: 권한 실패 시 기존 파일 보존 및 임시 파일 정리 검사 통과.

### I10. 정적 분석이 errno 처리와 불필요한 대입을 지적했다

- 분류: 개발 중 분석 진단.
- 대응: 할당 실패 시 ENOMEM을 명시하고 불필요한 상태 대입을 제거했다.
- 검증: 최종 Clang 엔진 정적 분석에서 진단 없음. ASan·UBSan 엔진 검사에서도 진단 없음.
- 범위: 이 도구들이 모든 런타임 오류의 부재를 보증하지는 않는다.

### I11. 기존 restorepreview 선택 패치가 적용되지 않았다

- 분류: 기존 기준 소스와 선택 패치의 불일치.
- 확인: 수정본 dry-run에서 9번 hunk 실패. 별도 임시 디렉터리에 기준 소스를 추출해 같은 실패를 재현했다.
- 대응: 신규 충돌 기능의 회귀와 분리해 기록하고 기존 선택 패치 자체는 수정하지 않았다.
- 범위: 기본 빌드 성공과 모든 선택 패치 조합 성공을 혼동하지 않는다.

### I12. 사용자 수동 resize 검사에서 실제 화면 결함을 발견했다

- 분류: 사용자 확인으로 드러난 제품 UI 결함, 발표의 대표 사례.
- 재현: 충돌 창을 띄운 채 창을 줄였다 키우면 이전 창의 테두리가 누적되고 안내가 잘렸다. 취소한 뒤에도 잔여 문구가 보였다.
- 원인: `delwin()`은 화면 지우기가 아니다. 작은 창 안내도 이전 높이에 기반해 잘못된 위치에 출력됐다.
- 수정: `cm_canvas()`에서 현재 크기를 반영하고 배경을 정리한다. resize 뒤에는 물리 화면을 강제 갱신한다. 안내는 첫 행에 너비 제한으로 출력한다. `cm_restore_browser()`로 종료 시 전체 탐색기를 다시 그린다.
- 검사 보완: 기존 ‘문구가 기록에 존재하는가’에서 실제 curses 물리 화면 버퍼의 잔상·배치 검사로 확대했다. 테스트용 계측은 배포 바이너리에 넣지 않는다.
- 검증: 새 회귀 2개는 수정 전 실패, 수정 후 통과. 이후 사용자 M20 재검사와 사진에서도 정상 복귀를 확인했다.
- 현재 결과: 자동 61개 통과, 1개 skip. 사용자 주요 수동 20개 최종 통과.

## 7. UI를 이렇게 구성한 이유

| 결정 | 이유 | 확인된 동작 / 한계 |
| --- | --- | --- |
| p/v 유지 | 기존 파일 탐색 흐름과 연결 | 사용자가 반복 수동 검사에서 같은 키 흐름을 사용 |
| 충돌 시 중앙 모달 | 비교와 결정에 집중하도록 정보 배치 | 수정 후 배경을 정리해 현재 창만 명확히 표시 |
| 원본/대상 비교 | 사용자가 상태를 바탕으로 선택 | 유형·바이트 크기·시각. 폴더 크기는 재귀 합계 아님 |
| Cancel 기본값 | Enter만으로 대치되지 않도록 보호 | 자동 UI 검사로 기본 Enter 취소 확인 |
| Replace 추가 Y | 대상 전용 항목도 없어지는 대치를 명시적으로 확인 | 파일·폴더 대치 수동 성공 |
| Merge 제한·회색 표시 | 두 실제 디렉터리의 엔트리 병합만 허용 | symlink 대상 디렉터리를 임의로 따라가지 않음 |
| 설명 문구 | Skip과 Cancel의 범위, 완료 작업 유지 안내 | 배치 전체 롤백을 제공하지 않음 |
| 유형별 전체 적용 | 반복 입력을 줄이면서 정책 오적용 제한 | 폴더 Merge 정책이 파일 Replace로 전파되지 않음 |
| 작업마다 정책 초기화 | 이전 선택이 다음 작업에 남지 않게 함 | 사용자 M18 확인 |
| 결과 요약·선택 유지 | 부분 완료 후 남은 항목을 재시도 | 부분 병합 루트는 유지되어 하위 충돌을 다시 물을 수 있음 |
| 64x19 최소 크기 | 비교표와 버튼을 읽을 수 있는 현재 배치 유지 | 사용성 연구로 입증한 최적치가 아닌 구현 기준 |
| 영어 UI | 기존 nnn과 용어·키 안내 일관성 유지 | 한글 파일명은 로케일 기반. UI 전체 번역은 별도 범위 |

## 8. 개발 산출물과 확인 가능한 협업 기록

| 구분 | 실제 확인한 내용 |
| --- | --- |
| 기준 저장소 | `vanishsomeday/nnn`, 최초 기준 a93d0bd4 |
| 기존 변경 보존 | 새로 clone한 checkout이 깨끗함을 확인한 뒤 구현 |
| 엔진 | `src/conflict.c`, `src/conflict.h` |
| UI·연동 | `src/conflict-ui.h`, 기존 `src/nnn.c`의 p/v 연결 |
| 문서 | README, CHANGELOG, man page, 구현 설명, 검증 기록 |
| 최초 게시 | b56d5cd1을 master에 push하고 원격 SHA 일치 확인 |
| 최신 resize 수정 | 사용자 검증 완료. 사용자 게시 요청에 따라 발표 자료와 함께 후속 커밋에 포함. 실제 원격 상태는 최신 Git 기록으로 확인 |
| 제안서의 팀 분담 | 엔진/화면 담당 계획이 있었음. 실제 개인별 커밋·PR·리뷰 이력과 동일하지 않음 |
| 이 대화의 역할 | AI 구현·검사 보조, 사용자의 직접 수동 실행과 결과·화면 피드백 |

남은 한계: 실제 Linux 실행, 실제 볼륨 간 이동, 원격 CI 결과 확인, ACL·xattr·소유권·hardlink 관계 보존 확대, 긴 경로 표시, 복사 중 진행 표시, 전원 장애 복구와 전체 배치 롤백. 원본/대상 재검증은 모든 적대적 경로 경쟁을 제거하지 않는다.

발표에서 확인하지 않은 성능 향상률, 사용성 만족도, 전체 코드 커버리지, 팀원 기여율, 업스트림 채택 실적을 추가하지 않는다.
