use super::{function_body, without_line_comments};

pub(super) fn assert_editor_routes(source: &str) {
    let source = without_line_comments(source);
    let audition = "if (outputRefused (hypha::output_owner::Activity::audition)) return;";
    for (action, select) in [
        (
            "referenceView.onSelectRef = [this]",
            "processorRef.selectReferenceRef()",
        ),
        (
            "referenceView.onSelectC = [this, chooseC]",
            "processorRef.selectReferenceC()",
        ),
        (
            "referenceView.onSelectB = [this]",
            "processorRef.selectReferenceB()",
        ),
    ] {
        // These argument-less lambdas omit () and have a fixed closing indentation;
        // only inspect this callback, not some other use of the same guard.
        assert_eq!(source.matches(action).count(), 1);
        let (_, tail) = source.split_once(action).expect(action);
        let (body, _) = tail.split_once("\n    };").expect(action);
        assert!(body.trim_start().starts_with('{'));
        let guard = body.find(audition).expect(action);
        let visible = body
            .find("processorRef.selectReferenceVisualSlot")
            .expect(action);
        let play = body.find(select).expect(action);
        assert!(
            guard < visible && visible < play,
            "{action} must refuse before changing or playing a slot"
        );
    }
    let menu = function_body(&source, "void KirinHyphaEditor::showMeterReferenceMenu");
    let choice = "[again, sounding, restore = runtime.referenceRestoreEpoch,\n              choice = hypha::reference_ui::CheckMenuChoice (*check)]";
    assert_eq!(menu.matches(choice).count(), 1);
    let (_, tail) = menu.split_once(choice).expect("the C row exists");
    let (c_row, _) = tail.split_once("\n        });").expect("the C row closes");
    let restore = c_row
        .find("if (now.referenceRestoreEpoch != restore)")
        .expect("C row must reject a restored session");
    let current = c_row
        .find("if (admission != Result::current)")
        .expect("C row must confirm the chosen receipt");
    let ordinary_c = c_row
        .find("if (sounding (now) == 3) editor.referenceView.onSelectC();")
        .expect("the C row's audible branch must use the ownership-guarded C button");
    assert!(restore < current && c_row[restore..current].contains("return;"));
    assert!(current < ordinary_c && c_row[current..ordinary_c].contains("return;"));
    assert!(c_row.contains("else { editor.dropReferenceAfterTail(); editor.processorRef.selectReferenceVisualSlot (2); }"));
    assert_eq!(c_row.matches("onSelectC()").count(), 1);
    assert!(
        !c_row.contains("editor.processorRef.selectReferenceC("),
        "no direct C audition from the row"
    );
}

pub(super) fn assert_version_and_audition_routes(editor: &str, pending: &str) {
    let refused = |source: &str, gate: &str| source.matches(gate).count();
    assert_editor_routes(editor);
    let version = "Activity::versionBlind)) return false;";
    assert_eq!(refused(editor, version), 1, "VERSION BLIND");
    let version_owner = function_body(
        source_fixture!(include_str!(
            "../../juce_shell/src/reference_audition/ReferenceComparisonStartIntent.cpp"
        )),
        "ReferenceStartIntent::Id ReferenceComparisonController::requestBlind",
    );
    assert!(
        version_owner.contains("outputDecision (output_owner::Activity::versionBlind).refused()")
    );
    let controller = "Activity::audition).refused()";
    assert_eq!(refused(pending, controller), 2, "controller");
}
