# 발표 준비 자료

10분 이내 발표를 준비하는 로컬 자료 묶음이다. 실제 PPT 파일은 포함하지 않는다.

## 읽는 순서

1. **[발표 스토리보드](STORYBOARD_KO.md)**: 표지 포함 10장, 목표 9분. 슬라이드별 제목, 넣을 문구, 화면 배치, 발표 멘트, 근거와 예상 질문.
2. **[테스트 전체 목록과 이슈 기록](TEST_CATALOG_KO.md)**: 사용자 수동 시나리오 20개, 자동 메서드 62개, 별도 검사, 개발 이슈 12개, UI 선택 이유.
3. **[스크린샷 출처](SCREENSHOT_MANIFEST.json)**와 `assets/`: 수정 전 5장, 수정 후 3장. 모두 사용자 원본을 그대로 복사했다.

## PPT에 우선 사용할 화면

| 용도 | 파일 |
| --- | --- |
| 현재 비교 UI 설명 | [after-02-dialog-medium.png](assets/after-02-dialog-medium.png) |
| 수정 전 테두리 누적 | [before-04-ghost-expanded.png](assets/before-04-ghost-expanded.png) |
| 수정 전 작은 창 안내 잘림 | [before-03-small-clipped.png](assets/before-03-small-clipped.png) |
| 수정 후 작은 창 안내 | [after-01-small-notice.png](assets/after-01-small-notice.png) |
| 수정 후 확대 정상 복귀 | [after-03-dialog-large.png](assets/after-03-dialog-large.png) |

## 숫자와 게시 상태

- 사용자 주요 수동 시나리오: 최종 20개 통과. 마지막 resize 항목은 실패 후 수정·재검사 통과.
- 핵심 자동 검사: 엔진 35개 통과/1개 skip, UI 16개 통과, 기존 선택 목록 10개 통과. 합계 61개 통과/1개 skip.
- 수동과 자동에는 중복이 있다. 두 숫자를 합쳐 서로 다른 기능 수로 쓰지 않는다.
- 실제 다른 파일시스템 이동은 미실행이다. EXDEV 주입 검사는 별도로 통과했다.
- 초기 구현은 `b56d5cd1`이다. 사용자 게시 요청에 따라 resize 수정, 수동 재검사 기록, 발표 자료와 스크린샷을 후속 커밋에 함께 포함한다. 실제 게시 여부는 저장소의 최신 커밋으로 확인한다.

발표 전 실제 원격 게시 상태와 발표자의 개인별 기여 기록을 확인한다. 최초 제안서의 역할 계획을 완료한 커밋·리뷰 실적으로 바꾸어 쓰지 않는다.

## 사용과 전달

`nnn-presentation-storyboard.zip`이 함께 제공되면 다른 위치에 압축을 풀어 사용할 수 있다. Markdown 문서와 스크린샷을 함께 보관해야 문서 안 이미지 연결이 유지된다. 저장소 소스 파일을 가리키는 상대 링크는 원래 저장소 안에서 열 때 유효하며, 자료 묶음만 압축 해제한 경우에는 원래 저장소에서 해당 소스를 확인한다.

상세 근거: [기존 검증 기록](../VALIDATION.md), [구현 설명](../CONFLICT_MANAGER_KO.md).
