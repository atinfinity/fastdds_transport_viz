# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The panel with a runner and a stream that start nothing, and the plugin."""
import json
import sys

from fastdds_transport_viz_cli.api import find_binary
import need_qt as qt
import pytest
from python_qt_binding.QtCore import QObject
from python_qt_binding.QtCore import Qt
from python_qt_binding.QtCore import Signal
from python_qt_binding.QtGui import QPalette
from python_qt_binding.QtWidgets import QWidget
from rqt_fastdds_transport_viz import model
from rqt_fastdds_transport_viz import plugin as plugin_module
from rqt_fastdds_transport_viz import runner
from rqt_fastdds_transport_viz import widget as module
from rqt_fastdds_transport_viz.plugin import TransportPlugin
from rqt_fastdds_transport_viz.widget import TransportWidget
from sse_server import event
from sse_server import head
from sse_server import Server
import test_model as docs


class FakeRunner(QObject):

    documents = Signal(list, int)
    stopped = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.running = False
        self.started = []
        self.stops = 0

    def start(self, argv):
        self.started.append(argv)
        self.running = True

    def stop(self):
        self.stops += 1
        self.running = False


class FakeStream(QObject):

    documents = Signal(list, int)
    stopped = Signal(str)
    state = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.running = False
        self.started = []

    def start(self, url):
        self.started.append(url)
        self.running = True

    def stop(self):
        self.running = False


class FakeDoctor(QObject):

    reported = Signal(object, str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.asked = []
        self.stops = 0

    def report(self, document):
        self.asked.append(document)

    def stop(self):
        self.stops += 1


@pytest.fixture
def panel():
    runner = FakeRunner()
    w = TransportWidget(runner=runner, doctor=FakeDoctor(), stream=FakeStream())
    w.fake = runner
    w.resize(1000, 600)
    w.show()
    qt.APP.processEvents()
    w.start()
    yield w
    w.close()


def show(panel, *topics, bad=0, **more):
    panel.fake.documents.emit([docs.document(*topics, **more)], bad)


def cells(item):
    return [item.text(i) for i in range(len(module.COLUMNS))]


def tops(panel):
    return [panel.tree.topLevelItem(i) for i in range(panel.tree.topLevelItemCount())]


def two():
    return (docs.topic('/a', [docs.pair()]),
            docs.topic('/b', [docs.pair('w2', **docs.BAD), docs.pair('w3')]))


def test_rows(panel):
    show(panel, *two())
    a, b = tops(panel)
    assert cells(a) == ['/a', 'SHM', '', '', '', '', '', '']
    assert cells(a.child(0)) == [
        '/talker -> /listener', 'SHM', 'certain', '', '', '', '+2', '']
    assert a.isExpanded() and b.childCount() == 2
    assert b.child(0).background(0).color() == module.PROBLEM_COLOR
    assert b.background(0).color() == module.PROBLEM_COLOR
    assert b.child(1).background(0).style() == Qt.BrushStyle.NoBrush
    assert '2 topics, 3 pairs, 1 with problems' in panel.status.text()


def test_the_measured_numbers(panel):
    measured = {
        'available': True, 'transports': ['UDPv4'], 'latency_s': {'mean': 0.00021},
        'delivered_per_s': 120.2, 'delivered_per_s_lower_bound': True}
    show(panel, docs.topic('/a', [docs.pair(measured=measured), docs.pair('w2')],
                           latency_s=0.00021), stats={'enabled': True})
    (a,) = tops(panel)
    assert [panel.tree.headerItem().text(i) for i in (3, 4, 5)] == ['Measured', 'Latency', 'Hz']
    assert cells(a)[3:6] == ['', '210 µs', '']
    assert cells(a.child(0))[3:6] == ['UDPv4', '210 µs', '≥120']
    assert cells(a.child(1))[3:6] == ['-', '-', '-']


def test_waiting(panel):
    assert panel.status.text() == 'waiting for the first document'


def test_the_state_outlives_a_frame(panel):
    many = [docs.topic(f'/t{i:02}', [docs.pair(f'w{i}')]) for i in range(40)]
    show(panel, *many)
    chosen = tops(panel)[30].child(0)
    panel.tree.setCurrentItem(chosen)
    tops(panel)[5].setExpanded(False)
    qt.APP.processEvents()
    bar = panel.tree.verticalScrollBar()
    bar.setValue(7)
    show(panel, *many[1:], docs.topic('/zz', [docs.pair('wz')]))
    qt.APP.processEvents()
    assert bar.value() == 7
    assert panel.tree.currentItem().data(0, module.KEY) == ('/t30', 'w30', 'r')
    assert [t.text(0) for t in tops(panel) if not t.isExpanded()] == ['/t05']
    assert 'writer: /talker on a (w30)' in panel.details.toPlainText()
    # it is gone for a frame, and chosen again when it is back
    show(panel, *many[:30])
    assert panel.details.toPlainText() == ''
    show(panel, *many)
    assert panel.tree.currentItem().data(0, module.KEY) == ('/t30', 'w30', 'r')
    tops(panel)[5].setExpanded(True)
    show(panel, *many)
    assert all(t.isExpanded() for t in tops(panel))


def test_a_collapsed_topic_stays_so_with_its_pair_chosen(panel):
    show(panel, *two())
    panel.tree.setCurrentItem(tops(panel)[0].child(0))
    tops(panel)[0].setExpanded(False)
    for _ in range(2):
        show(panel, *two())
        qt.APP.processEvents()
        assert [t.isExpanded() for t in tops(panel)] == [False, True]
        assert panel.tree.currentItem().data(0, module.KEY) == ('/a', 'w', 'r')
    tops(panel)[0].setExpanded(True)
    show(panel, *two())
    assert tops(panel)[0].isExpanded()
    assert panel.tree.hasAutoScroll()       # for the keyboard


def test_details_keep_their_selection(panel):
    show(panel, *two())
    panel.tree.setCurrentItem(tops(panel)[0].child(0))
    panel.details.selectAll()
    show(panel, *two())
    assert panel.details.textCursor().hasSelection()
    panel.tree.setCurrentItem(tops(panel)[0])
    assert 'DDS: rt/a' in panel.details.toPlainText()


def test_filter_and_problems_only(panel):
    show(panel, *two())
    panel.filter.setText('^/a$')
    assert [t.text(0) for t in tops(panel)] == ['/a']
    panel.filter.setText('(')
    assert len(tops(panel)) == 2
    assert 'invalid filter' in panel.status.text()
    panel.filter.setText('')
    panel.problems.setChecked(True)
    (b,) = tops(panel)
    assert b.childCount() == 1
    assert panel.fake.started == [panel.arguments()]


def test_rows_left_out(panel, monkeypatch):
    monkeypatch.setattr('rqt_fastdds_transport_viz.model.MAX_ROWS', 2)
    show(panel, *two())
    assert [t.text(0) for t in tops(panel)] == [
        '/a', '3 more rows not shown: narrow the filter']
    panel.tree.setCurrentItem(tops(panel)[1])
    assert panel.details.toPlainText() == ''


def test_restart_to_apply(panel):
    assert panel.start_button.text() == 'Restart'
    for change, back in (
            (lambda: panel.domain.setValue(3), lambda: panel.domain.setValue(-1)),
            (lambda: panel.interval.setValue(5), lambda: panel.interval.setValue(2)),
            (lambda: panel.stats.setChecked(True), lambda: panel.stats.setChecked(False)),
            (lambda: panel.every.setChecked(True), lambda: panel.every.setChecked(False))):
        change()
        assert panel.start_button.text() == 'Restart to apply'
        back()
        assert panel.start_button.text() == 'Restart'
    panel.domain.setValue(0)
    panel.stats.setChecked(True)
    show(panel, *two())
    panel.start_button.click()
    assert panel.fake.started[1:] == [
        ['--watch', '--json', '--interval', '2', '--domain', '0', '--stats']]
    assert panel.start_button.text() == 'Restart'
    assert tops(panel) == []


def test_stop_keeps_what_it_showed(panel):
    show(panel, *two())
    panel.stop_button.click()
    assert not panel.stop_button.isEnabled()
    assert panel.start_button.text() == 'Start'
    assert panel.status.text().startswith('stopped | domain 0')
    assert len(tops(panel)) == 2
    grey = panel.palette().color(QPalette.ColorGroup.Disabled, QPalette.ColorRole.Text)
    black = panel.palette().color(QPalette.ColorGroup.Active, QPalette.ColorRole.Text)
    assert grey != black
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == grey
    panel.tree.setCurrentItem(tops(panel)[0])
    assert panel.details.toPlainText()
    panel.domain.setValue(3)
    assert panel.start_button.text() == 'Start'
    panel.start()
    assert panel.status.text() == 'waiting for the first document'
    assert panel.stop_button.isEnabled()
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == black


def test_the_end_of_the_child(panel):
    show(panel, *two())
    panel.fake.running = False
    panel.fake.stopped.emit('transport_viz exited with 1:\n<b>no</b>')
    assert panel.status.text().startswith('transport_viz exited with 1: <b>no</b> | domain')
    assert panel.start_button.text() == 'Start'


def test_not_a_document(panel):
    show(panel, *two(), bad=2)
    panel.fake.documents.emit([{'x': 1}], 1)
    assert panel.status.text().startswith('unexpected document | 3 lines not read | domain 0')
    assert len(tops(panel)) == 2
    show(panel, *two())
    assert 'unexpected' not in panel.status.text()


def test_every_document_of_a_read_counts(panel):
    key = {**docs.KEY, 'topic': '/a'}
    panel.fake.documents.emit([
        docs.document(*two(), changes=docs.changes(added_pairs=[key])),
        docs.document(*two(), changes=docs.changes())], 0)
    assert tops(panel)[0].child(0).text(7) == '+'


def test_markup_is_text(panel):
    markup = '<img src=x><b>bold</b>'
    show(panel, docs.topic(markup, [docs.pair(writer_node=markup, reasons=[markup])]))
    (t,) = tops(panel)
    assert t.text(0) == markup
    panel.tree.setCurrentItem(t.child(0))
    assert markup in panel.details.toPlainText()
    assert panel.status.textFormat() == Qt.TextFormat.PlainText
    assert all(i.toolTip(c) == '' for i in (t, t.child(0)) for c in range(6))


class Settings(dict):

    def set_value(self, key, value):
        self[key] = value

    def value(self, key, default=None):
        return self.get(key, default)


def test_settings(panel):
    panel.domain.setValue(7)
    panel.interval.setValue(9)
    panel.stats.setChecked(True)
    panel.every.setChecked(True)
    panel.filter.setText('/x')
    panel.problems.setChecked(True)
    panel.splitter.setSizes([100, 400])
    panel.tabs.setCurrentWidget(panel.doctor)
    saved = Settings()
    panel.save(saved)
    assert saved['tab'] == 1
    other = TransportWidget(runner=FakeRunner(), doctor=FakeDoctor())
    other.resize(panel.size())
    other.show()
    # as a settings file gives them back
    other.restore(Settings(
        {k: v if k == 'splitter' else str(v).lower() for k, v in saved.items()}))
    again = Settings()
    other.save(again)
    qt.APP.processEvents()
    above, below = other.splitter.sizes()
    assert below > 3 * above
    del saved['splitter'], again['splitter']
    assert again == saved
    other.close()


def test_restoring_the_doctor_tab_asks_for_a_report(panel):
    show(panel, *two())
    assert panel.tabs.currentWidget() is panel.details and panel._doctor.asked == []
    panel.restore(Settings({'tab': '1'}))
    assert panel.tabs.currentWidget() is panel.doctor
    assert panel._doctor.asked == [docs.document(*two())]
    panel.restore(Settings({'tab': '1'}))
    assert len(panel._doctor.asked) == 1


def test_the_doctor_tab_restored_before_a_document(panel):
    # as the plugin does: the settings, then the observation
    panel.restore(Settings({'tab': 1}))
    assert panel._doctor.asked == []
    show(panel, *two())
    assert panel._doctor.asked == [docs.document(*two())]


def test_settings_of_nothing_and_of_junk(panel):
    other = TransportWidget(runner=FakeRunner())
    start = other.arguments()
    other.restore(Settings())
    assert other.arguments() == start == ['--watch', '--json', '--interval', '2']
    other.restore(Settings(
        {'domain': 'x', 'interval': [], 'stats': 'x', 'all': 3, 'splitter': 'x', 'tab': 'x'}))
    assert other.arguments() == start
    other.restore(Settings({'tab': '7'}))
    assert other.tabs.currentWidget() is other.details
    other.restore(Settings({'domain': '9999', 'interval': '-4'}))
    assert (other.domain.value(), other.interval.value()) == (232, 1)


def test_closing_ends_the_child(panel):
    stops = panel._doctor.stops
    panel.close()
    assert not panel.fake.running
    assert panel._doctor.stops == stops + 1


def report_cells(panel):
    tree = panel.report_tree
    return [[tree.topLevelItem(i).text(c) for c in range(len(module.REPORT_COLUMNS))]
            for i in range(tree.topLevelItemCount())]


def test_the_report_is_asked_for_while_it_is_to_be_seen(panel):
    doctor = panel._doctor
    show(panel, *two())
    show(panel, *two())
    assert doctor.asked == []
    panel.tabs.setCurrentWidget(panel.doctor)
    assert doctor.asked == [docs.document(*two())]
    # once for a document
    panel.tabs.setCurrentWidget(panel.details)
    panel.tabs.setCurrentWidget(panel.doctor)
    panel.filter.setText('/a')
    assert len(doctor.asked) == 1
    show(panel, docs.topic('/c'))
    assert doctor.asked[1:] == [docs.document(docs.topic('/c'))]
    # not for what is no document
    panel.fake.documents.emit([{'x': 1}], 1)
    assert len(doctor.asked) == 2
    panel.tabs.setCurrentWidget(panel.details)
    show(panel, *two())
    assert len(doctor.asked) == 2


def test_no_report_before_a_document(panel):
    panel.tabs.setCurrentWidget(panel.doctor)
    assert panel._doctor.asked == []
    show(panel, *two())
    assert len(panel._doctor.asked) == 1


def test_the_report(panel):
    panel.tabs.setCurrentWidget(panel.doctor)
    show(panel, *two())
    panel._doctor.reported.emit(docs.REPORT, '')
    assert [panel.report_tree.headerItem().text(i) for i in range(4)] == [
        'Severity', 'Code', 'Pairs', 'Topics']
    assert report_cells(panel) == [
        ['error', 'split', '3', '2'], ['warning', 'stale', '0', '0'],
        ['info', 'one-host', '5', '3']]
    # the worst one, until another is chosen
    assert panel.report_details.toPlainText().splitlines() == [
        'split [error]', '    It is split.', '    fix: Join it.', '',
        'pairs: 3, topics: 2', '    /a', '    /b']
    colours = [panel.report_tree.topLevelItem(i).background(0) for i in range(3)]
    assert colours[0].color() == colours[1].color() == module.PROBLEM_COLOR
    assert colours[2].style() == Qt.BrushStyle.NoBrush
    assert panel.report_status.text() == (
        'worst: error | 1 errors, 1 warnings, 1 info | 5 pairs, 3 topics')
    # the chosen code outlives a report
    panel._doctor.reported.emit({**docs.REPORT, 'problems': docs.REPORT['problems'][::-1]}, '')
    assert panel.report_details.toPlainText().startswith('one-host [info]')
    panel.report_tree.setCurrentItem(panel.report_tree.topLevelItem(1))
    assert panel.report_details.toPlainText().startswith('stale [warning]\n    Old files.')
    panel.report_details.selectAll()
    panel._doctor.reported.emit(docs.REPORT, '')
    assert panel.report_tree.currentItem().text(1) == 'stale'
    assert [row[1] for row in report_cells(panel)] == ['split', 'stale', 'one-host']
    assert panel.report_details.textCursor().hasSelection()
    # and is not there for ever
    panel._doctor.reported.emit({**docs.REPORT, 'problems': docs.REPORT['problems'][:1]}, '')
    assert panel.report_details.toPlainText().startswith('split [error]')
    panel._doctor.reported.emit(docs.REPORT, '')
    assert panel.report_tree.currentItem().text(1) == 'stale'


def test_no_report(panel):
    panel._doctor.reported.emit(docs.REPORT, '')
    panel._doctor.reported.emit(
        None, 'transport_viz doctor exited with 3: <b>no</b>\n' + 'x' * 2000)
    assert report_cells(panel) == [] and panel.report_details.toPlainText() == ''
    said = panel.report_status
    assert said.text().startswith('transport_viz doctor exited with 3: <b>no</b> x')
    assert len(said.text()) == 1000 and said.textFormat() == Qt.TextFormat.PlainText
    panel._doctor.reported.emit({'problems': 3}, '')
    assert report_cells(panel) == [] and said.text() == 'unexpected report'


def test_rows_of_the_report_left_out(panel, monkeypatch):
    monkeypatch.setattr(model, 'MAX_ROWS', 2)
    panel._doctor.reported.emit(docs.REPORT, '')
    assert len(report_cells(panel)) == 2
    assert panel.report_status.text() == (
        'worst: error | 1 errors, 1 warnings, 1 info | 5 pairs, 3 topics | 1 more rows not shown')


def test_a_doctor_that_does_not_end_is_said_in_the_tab(tmp_path, monkeypatch):
    """The panel with a ``transport_viz doctor`` that hangs."""
    path = tmp_path / 'fake_transport_viz'
    path.write_text(f'#!{sys.executable}\nimport time\ntime.sleep(60)\n')
    path.chmod(0o755)
    monkeypatch.setenv('TRANSPORT_VIZ_BINARY', str(path))
    monkeypatch.setattr(runner, 'DOCTOR_MS', 300)
    w = TransportWidget(runner=FakeRunner())
    w.start()
    w._runner.documents.emit([docs.document(*two())], 0)
    w._doctor.reported.emit(docs.REPORT, '')
    assert len(report_cells(w)) == 3
    w.tabs.setCurrentWidget(w.doctor)
    assert w._doctor.running
    qt.wait_until(lambda: not w._doctor.running)
    assert w.report_status.text() == 'transport_viz doctor did not end in 0.3 s: stopped'
    # the report of an older document does not stay
    assert report_cells(w) == [] and w.report_details.toPlainText() == ''
    w.close()


def test_a_restart_forgets_the_report(panel):
    panel.tabs.setCurrentWidget(panel.doctor)
    show(panel, *two())
    panel._doctor.reported.emit(docs.REPORT, '')
    stops = panel._doctor.stops
    panel.start()
    assert panel._doctor.stops == stops + 1
    assert report_cells(panel) == [] and panel.report_status.text() == ''
    show(panel, *two())
    assert len(panel._doctor.asked) == 2
    # and a stop keeps it
    panel._doctor.reported.emit(docs.REPORT, '')
    panel.stop()
    assert len(report_cells(panel)) == 3


def test_the_report_of_the_binary():
    """The panel with the real ``transport_viz doctor``, where there is one."""
    if not (docs.SAMPLES.is_dir() and find_binary()):
        pytest.skip('no transport_viz or no web/sample here')
    w = TransportWidget(runner=FakeRunner())
    w.tabs.setCurrentWidget(w.doctor)
    w.start()
    w._runner.documents.emit([json.loads((docs.SAMPLES / 'sample.json').read_text())], 0)
    qt.wait_until(lambda: w.report_status.text())
    assert w.report_status.text() == (
        'worst: warning | 0 errors, 3 warnings, 12 info | 28 pairs, 4 topics')
    assert w.report_tree.topLevelItemCount() == 15
    assert w.report_tree.topLevelItem(0).text(1) == 'reader-no-shm-locator'
    assert 'fix: Enable SHM on the reader' in w.report_details.toPlainText()
    w.close()


# ---- the other sources ----

RECORDING = docs.SAMPLES / 'recording.jsonl'
needs_samples = pytest.mark.skipif(not docs.SAMPLES.is_dir(), reason='no web/sample here')
GREY = (QPalette.ColorGroup.Disabled, QPalette.ColorRole.Text)


def saved(tmp_path, *documents, name='saved.json'):
    path = tmp_path / name
    path.write_text('\n'.join(json.dumps(d) for d in documents))
    return str(path)


def test_a_document_of_a_file(panel, tmp_path):
    path = saved(tmp_path, docs.document(*two()))
    assert panel.domain.isEnabled() and panel.stats.isEnabled()
    panel.source.setText(f'  {path} ')
    assert panel.start_button.text() == 'Restart to apply'
    assert not any(w.isEnabled() for w in (
        panel.domain, panel.interval, panel.stats, panel.every))
    panel.start_button.click()
    # the child is ended, and there is none for a file
    assert not panel.fake.running and len(panel.fake.started) == 1
    assert not panel._stream.running
    assert len(tops(panel)) == 2
    assert panel.status.text() == (
        f'{path} | domain 0 | 2026-12-01T00:00:00Z | 2 topics, 3 pairs, 1 with problems'
        ' | +0 ~0 -0')
    assert not panel.frame.isVisible()
    assert panel.start_button.text() == 'Start' and not panel.stop_button.isEnabled()
    # not grey: nothing ended
    assert panel.tree.palette().color(QPalette.ColorRole.Text) != panel.palette().color(*GREY)
    panel.source.setText('')
    assert panel.domain.isEnabled()
    panel.start_button.click()
    assert len(panel.fake.started) == 2 and tops(panel) == []
    assert panel.status.text() == 'waiting for the first document'


def test_return_opens_the_source(panel, tmp_path):
    panel.source.setText(saved(tmp_path, docs.document(*two())))
    panel.source.returnPressed.emit()
    assert len(tops(panel)) == 2


def test_the_report_on_a_file(panel, tmp_path):
    panel.tabs.setCurrentWidget(panel.doctor)
    panel.source.setText(saved(tmp_path, docs.document(*two())))
    panel.start()
    assert panel._doctor.asked == [docs.document(*two())]


@needs_samples
def test_the_frames_of_a_recording(panel):
    panel.tabs.setCurrentWidget(panel.doctor)
    panel.source.setText(str(RECORDING))
    panel.start()
    assert panel.frame.isVisible()
    assert (panel.frame.minimum(), panel.frame.maximum(), panel.frame.value()) == (1, 25, 25)
    assert panel.frame.text() == 'Frame 25 of 25'
    assert panel.status.text().startswith(
        f'{RECORDING}: frame 25 of 25 | domain 0 | 2026-09-21T15:45:44Z | 1 topics, 1 pairs')
    assert [d['observed_at'] for d in panel._doctor.asked] == ['2026-09-21T15:45:44Z']
    (topic,) = tops(panel)
    assert topic.child(0).text(7) == ''
    # the pair that the frame before left out
    panel.frame.setValue(7)
    assert panel.status.text().startswith(
        f'{RECORDING}: frame 7 of 25 | domain 0 | 2026-09-21T15:45:26Z')
    assert [d['observed_at'] for d in panel._doctor.asked][1:] == ['2026-09-21T15:45:26Z']
    assert tops(panel)[0].child(0).text(7) == '+'
    # marked for three frames, as while it was recorded: the one that left in 6, the new one of 7
    marks = []
    for number in (5, 6, 8, 9, 10, 1):
        panel.frame.setValue(number)
        (topic,) = tops(panel)
        marks.append([topic.child(i).text(7) for i in range(topic.childCount())])
    assert marks == [[''], ['-'], ['+', '-'], ['+'], [''], ['']]
    # another source has no frames
    panel.source.setText('')
    panel.start()
    assert not panel.frame.isVisible()
    panel.frame.setValue(3)
    assert tops(panel) == []


def test_the_lines_of_a_recording_that_are_none(panel, tmp_path):
    path = tmp_path / 'r.jsonl'
    path.write_text(f'{json.dumps(docs.document(*two()))}\nno\n{json.dumps(docs.document())}\n[')
    panel.source.setText(str(path))
    panel.start()
    assert panel.status.text().startswith(f'{path}: frame 2 of 2 | 2 lines not read | domain 0')
    assert tops(panel) == []
    panel.frame.setValue(1)
    assert len(tops(panel)) == 2
    assert panel.status.text().startswith(f'{path}: frame 1 of 2 | 2 lines not read | domain 0')


def test_a_file_that_cannot_be_opened(panel, tmp_path):
    show(panel, *two())
    panel.source.setText(str(tmp_path / 'none.json'))
    panel.start()
    assert panel.status.text() == (
        f"{tmp_path / 'none.json'}: cannot open: [Errno 2] No such file or directory: "
        f"'{tmp_path / 'none.json'}'")
    assert tops(panel) == [] and not panel.frame.isVisible()
    path = tmp_path / '<b>x.json'
    path.write_text('{"x": 1}')
    panel.source.setText(str(path))
    panel.start()
    assert panel.status.text() == f'{path}: cannot open: no transport_viz --json document'
    # a file that opens after one that did not
    path.write_text(json.dumps(docs.document(*two())))
    panel.start()
    assert len(tops(panel)) == 2 and panel.status.text().startswith(f'{path} | domain 0 | ')


def test_open_asks_for_a_file(panel, tmp_path, monkeypatch):
    path = saved(tmp_path, docs.document(*two()))
    asked = []

    def dialog(parent, title, start, filters):
        asked.append((title, start, filters))
        return (path if len(asked) == 1 else '', filters)

    monkeypatch.setattr(module.QFileDialog, 'getOpenFileName', dialog)
    panel.browse.click()
    assert panel.source.text() == path and len(tops(panel)) == 2
    assert asked == [('Open a document or a recording', '',
                      'JSON and JSON Lines (*.json *.jsonl);;All files (*)')]
    # no file chosen: nothing changes
    panel.browse.click()
    assert asked[1][1] == path
    assert panel.source.text() == path and len(tops(panel)) == 2


def test_a_stream(panel):
    panel.source.setText('http://robot:8765/')
    assert panel.start_button.text() == 'Restart to apply' and not panel.domain.isEnabled()
    panel.start_button.click()
    stream = panel._stream
    assert stream.started == ['http://robot:8765/events'] and not panel.fake.running
    assert panel.start_button.text() == 'Restart' and panel.stop_button.isEnabled()
    assert panel.status.text() == 'http://robot:8765/events'
    stream.state.emit('connecting')
    assert panel.status.text() == 'http://robot:8765/events: connecting'
    stream.state.emit('connected')
    stream.documents.emit([docs.document(*two())], 1)
    assert len(tops(panel)) == 2
    assert panel.status.text().startswith(
        'http://robot:8765/events: connected | 1 lines not read | domain 0 | ')
    black = panel.tree.palette().color(QPalette.ColorRole.Text)
    assert black != panel.palette().color(*GREY)
    # a lost connection: the rows stay as they are, the stream goes on
    stream.state.emit('Connection refused;\n<b>connecting again</b>')
    assert panel.status.text().startswith(
        'http://robot:8765/events: Connection refused; <b>connecting again</b> | 1 lines')
    assert len(tops(panel)) == 2 and panel.stop_button.isEnabled()
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == black
    panel.source.setText('http://other:1')
    assert panel.start_button.text() == 'Restart to apply'
    panel.source.setText(' http://robot:8765/ ')
    assert panel.start_button.text() == 'Restart'
    panel.stop_button.click()
    assert not stream.running and not panel.stop_button.isEnabled()
    assert panel.status.text().startswith('http://robot:8765/events: stopped | 1 lines')
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == panel.palette().color(*GREY)
    assert len(tops(panel)) == 2


def test_the_password_of_a_url_is_not_shown(panel):
    panel.source.setText('http://me:secret@robot:8765')
    panel.start()
    assert panel._stream.started == ['http://me:secret@robot:8765/events']
    panel._stream.state.emit('connecting')
    assert panel.status.text() == 'http://robot:8765/events: connecting'


def test_the_end_that_a_stream_tells(panel):
    panel.source.setText('http://robot:8765')
    panel.start()
    stream = panel._stream
    stream.state.emit('connected')
    stream.documents.emit([docs.document()], 0)
    stream.running = False
    stream.stopped.emit('transport_viz exited with code 3')
    assert panel.status.text().startswith(
        'http://robot:8765/events: transport_viz exited with code 3 | domain 0 | ')
    assert panel.start_button.text() == 'Start' and not panel.stop_button.isEnabled()


def test_no_stream(panel):
    panel.source.setText('https://robot/viz/index.html?live=1')
    panel.start()
    stream = panel._stream
    assert stream.started == ['https://robot/viz/events']
    stream.state.emit('connecting')
    stream.running = False
    stream.stopped.emit('no stream of events: HTTP 404')
    assert panel.status.text() == 'https://robot/viz/events: no stream of events: HTTP 404'
    assert panel.start_button.text() == 'Start' and not panel.stop_button.isEnabled()


def test_a_child_after_a_stream(panel):
    panel.source.setText('http://robot:8765')
    panel.start()
    panel._stream.state.emit('connected')
    panel.source.setText('')
    panel.start()
    assert not panel._stream.running and panel.fake.running
    assert panel.status.text() == 'waiting for the first document'


def test_the_report_on_a_stream(panel):
    panel.tabs.setCurrentWidget(panel.doctor)
    panel.source.setText('http://robot:8765')
    panel.start()
    panel._stream.documents.emit([docs.document(*two())], 0)
    assert panel._doctor.asked == [docs.document(*two())]


def test_closing_ends_the_stream(panel):
    panel.source.setText('http://robot:8765')
    panel.start()
    panel.close()
    assert not panel._stream.running


def test_the_source_is_a_setting(panel, tmp_path):
    path = saved(tmp_path, docs.document(*two()))
    panel.source.setText(path)
    settings = Settings()
    panel.save(settings)
    assert settings['source'] == path
    other = TransportWidget(runner=FakeRunner(), doctor=FakeDoctor(), stream=FakeStream())
    other.restore(settings)
    # as the plugin does: the settings, then the start
    other.start()
    assert other.source.text() == path and other.tree.topLevelItemCount() == 2
    assert other._runner.started == []
    other.restore(Settings())
    assert other.source.text() == ''
    other.close()


def binary_report(w):
    qt.wait_until(lambda: w.report_status.text())
    assert w.report_status.text() == (
        'worst: warning | 0 errors, 3 warnings, 12 info | 28 pairs, 4 topics')
    assert w.report_tree.topLevelItemCount() == 15


def test_the_report_of_the_binary_on_a_file():
    """The panel with a file, the real stream and the real ``transport_viz doctor``."""
    if not (docs.SAMPLES.is_dir() and find_binary()):
        pytest.skip('no transport_viz or no web/sample here')
    w = TransportWidget(runner=FakeRunner())
    w.tabs.setCurrentWidget(w.doctor)
    w.source.setText(str(docs.SAMPLES / 'sample.json'))
    w.start()
    assert w._runner.started == [] and w.tree.topLevelItemCount() == 4
    binary_report(w)
    w.close()


def test_the_report_of_the_binary_on_a_stream():
    """The panel with a server on the loopback and the real ``transport_viz doctor``."""
    if not (docs.SAMPLES.is_dir() and find_binary()):
        pytest.skip('no transport_viz or no web/sample here')

    def answer(handler, n):
        head(handler)
        event(handler, 'document', json.loads((docs.SAMPLES / 'sample.json').read_text()), 1)
        server.wait()

    server = Server(answer)
    try:
        w = TransportWidget(runner=FakeRunner())
        w.tabs.setCurrentWidget(w.doctor)
        w.source.setText(server.url)
        w.start()
        qt.wait_until(lambda: w.tree.topLevelItemCount() == 4)
        assert w.status.text().startswith(
            f'{server.url}/events: connected | domain 0 | 2026-09-22T04:01:17Z | ')
        assert w._runner.started == []
        binary_report(w)
        w.close()
    finally:
        server.close()


class Context:

    def __init__(self):
        self.widget = None

    def serial_number(self):
        return 2

    def add_widget(self, widget):
        self.widget = widget


def test_plugin(monkeypatch):
    runners = []

    class Panel(TransportWidget):

        def __init__(self):
            runners.append(FakeRunner())
            super().__init__(runner=runners[-1], doctor=FakeDoctor())

    monkeypatch.setattr(plugin_module, 'TransportWidget', Panel)
    monkeypatch.setattr(plugin_module.Plugin, '__init__', lambda self, _: QObject.__init__(self))
    context = Context()
    plugin = TransportPlugin(context)
    assert isinstance(context.widget, QWidget)
    assert context.widget.windowTitle() == 'Fast DDS Transports (2)'
    # the settings are restored before the observation starts
    plugin.restore_settings(None, Settings({'domain': 4}))
    assert runners[0].started == []
    qt.wait_until(lambda: runners[0].started)
    assert runners[0].started[0][-2:] == ['--domain', '4']
    saved = Settings()
    plugin.save_settings(None, saved)
    assert saved['domain'] == 4
    plugin.shutdown_plugin()
    assert not runners[0].running


def test_a_plugin_that_ends_at_once_starts_nothing(monkeypatch):
    runner = FakeRunner()
    monkeypatch.setattr(plugin_module, 'TransportWidget', lambda: TransportWidget(runner=runner))
    monkeypatch.setattr(plugin_module.Plugin, '__init__', lambda self, _: QObject.__init__(self))
    plugin = TransportPlugin(Context())
    plugin.shutdown_plugin()
    for _ in range(10):
        qt.APP.processEvents()
    assert runner.started == []
