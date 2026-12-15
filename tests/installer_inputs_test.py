"""Installer input regressions: split/unpacked sources, dialogs, and paths passed to the CLI.

Run with Python 3.14. The real Linux dialog test needs a display (xvfb-run works in CI).
Fixtures contain only synthetic bytes, never game data or console keys.
"""
import io
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from installer import steps, layout, recent
from installer.guilogic import Form
from installer.events import Reporter


class SourcesTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.base = self.folder / 'base.xci'
        self.update = self.folder / 'update.nsp'
        self.keys = self.folder / 'fixture.keys'
        for p in (self.base, self.update, self.keys):
            p.write_bytes(b'fixture')
        self.ctx = SimpleNamespace(options=SimpleNamespace(base=self.base, update=self.update, keys=self.keys),
                                   temp=self.folder / 'work', reporter=Reporter(out=io.StringIO()))

    def test_unpacked_sources_reach_input_check_and_extraction(self):
        unpacked = self.folder / 'unpacked.nsp'
        unpacked.write_bytes(b'unpacked')
        def unpack(ctx):
            ctx.unpacked = {'base': unpacked}
        with mock.patch.object(steps, 'load_keys', return_value={'header_key': 'fixture'}), \
                mock.patch.object(steps.Check, 'unpack', side_effect=unpack), \
                mock.patch.object(steps.Check, 'open_input', return_value=1) as opened:
            self.assertEqual(steps.Check().inputs(self.ctx), 2)
        self.assertEqual(opened.call_args_list[0].args[1], unpacked)
        self.assertEqual(steps.game_files(self.ctx), (unpacked, self.update))

    def test_combined_split_is_reused_and_changed_source_invalidates_it(self):
        self.ctx.options.update = None
        self.base.write_bytes(b'BASEUPDATE')
        parts = ([('base.nca', 0, 4)], [('update.nca', 4, 6)])
        check = steps.Check()
        check.split(self.ctx, parts)
        halves = steps.game_files(self.ctx)
        self.assertNotEqual(halves[0], halves[1])
        self.assertEqual(steps.given_files(self.ctx), (self.base, self.base))
        for p in halves:
            self.assertTrue(p.read_bytes().startswith(b'PFS0'))
        with mock.patch.object(steps.extract, 'split_combined_xci', wraps=steps.extract.split_combined_xci) as split:
            check.split(self.ctx, parts)
            split.assert_not_called()
            self.base.write_bytes(b'BASEUPDATECHANGED')
            check.split(self.ctx, parts)
            split.assert_called_once()
        check.unpack(self.ctx)  # no Path(None) for the omitted update
        self.assertEqual(steps.game_files(self.ctx), halves)

    def test_single_plain_xci_requires_an_update_before_compilation(self):
        self.ctx.options.update = None
        with self.assertRaises(steps.InstallError) as error:
            steps.Check().inputs(self.ctx)
        self.assertEqual(error.exception.id, 'check.inputs_needed')

    def test_missing_keys_stop_the_check(self):
        self.keys.unlink()
        with self.assertRaises(steps.InstallError) as error:
            steps.Check().inputs(self.ctx)
        self.assertEqual(error.exception.id, 'check.input_missing')

    def test_seeded_shaders_are_not_treated_as_completed_on_resume(self):
        (self.folder / 'seed-answers.bin').write_bytes(b'seed')
        ctx = SimpleNamespace(dest=self.folder, layout=SimpleNamespace(xlate=Path('totk_xlate')))
        with mock.patch.dict(os.environ, {steps.PENDING_SHADERS: str(self.folder / 'pending')}):
            self.assertFalse(steps.Prepare().current(ctx, {}))

    def test_form_requires_update_for_nsp_but_allows_combined_xci(self):
        form = Form(base=str(self.base), keys=str(self.keys), dest=str(self.folder / 'out'), lang='en-US')
        self.assertEqual(form.problems(), [])
        form.base = str(self.update)
        self.assertIn('ui.need_update', form.problems())


@unittest.skipUnless(os.environ.get('DISPLAY') or os.name == 'nt', 'needs a desktop or Xvfb')
class DialogTest(unittest.TestCase):
    def setUp(self):
        from installer import gui
        self.gui = gui
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name) / 'Game files á'
        self.folder.mkdir()
        env = mock.patch.dict(os.environ, {recent.ENV: str(self.folder / 'recent.json')})
        env.start()
        self.addCleanup(env.stop)
        self.root = gui.tk.Tk()
        self.addCleanup(self.root.destroy)
        self.app = gui.App(self.root, 'en', layout.dev_layout(ROOT))
        self.root.update()

    def test_pickers_and_start_pass_selected_paths_without_shell_splitting(self):
        for name, title in [('base', 'ui.pick_game'), ('update', 'ui.pick_update'), ('keys', 'ui.pick_keys')]:
            path = self.folder / (name + '.nsp' if name != 'keys' else 'prod.keys')
            path.write_bytes(b'fixture')
            with mock.patch.object(self.gui.filedialog, 'askopenfilename', return_value=str(path)) as dialog:
                self.app.pick_file(name, title)
                self.assertIs(dialog.call_args.kwargs['parent'], self.root)
            with mock.patch.object(self.gui.filedialog, 'askopenfilename', return_value=''):
                self.app.pick_file(name, title)
            self.assertEqual(self.app.vars[name].get(), str(path))
        for name, picker in [('firmware', self.app.pick_firmware), ('dest', self.app.pick_dest)]:
            path = self.folder / name
            path.mkdir()
            with mock.patch.object(self.gui.filedialog, 'askdirectory', return_value=str(path)) as dialog:
                picker()
                self.assertIs(dialog.call_args.kwargs['parent'], self.root)
            self.assertEqual(self.app.vars[name].get(), str(path))
        with mock.patch.object(self.app, 'begin') as begin:
            self.app.start()
            begin.assert_called_once()
            command = begin.call_args.args[0]
            for name in ('base', 'update', 'keys', 'firmware', 'dest'):
                self.assertEqual(command[command.index('--' + name) + 1], self.app.vars[name].get())
            self.app.vars['keys'].set(str(self.folder / 'missing.keys'))
            begin.reset_mock()
            self.app.start()
            begin.assert_not_called()

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Tcl file dialog on Linux')
    def test_real_file_dialog_opens_selects_and_cancels(self):
        # Drive Tk's real modal dialog rather than mocking askopenfilename: missing Tcl resources and malformed
        # file filters must fail this test. A timer selects a synthetic file through the dialog's completion command.
        path = self.folder / 'Game.XCI'
        path.write_bytes(b'fixture')
        errors = []
        for cancel in (False, True):
            def finish():
                try:
                    if cancel:
                        self.root.tk.call('::tk::dialog::file::CancelCmd', '.__tk_filedialog')
                    else:
                        self.root.tk.call('::tk::dialog::file::Done', '.__tk_filedialog', str(path))
                except Exception as e:
                    errors.append(str(e))
                    self.root.tk.setvar('::tk::Priv(selectFilePath)', '')
            timer = self.root.after(250, finish)
            try:
                self.app.pick_file('base', 'ui.pick_game')
            finally:
                self.root.after_cancel(timer)
            self.assertEqual(errors, [])
            self.assertEqual(self.app.vars['base'].get(), str(path))

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux folder opener')
    def test_real_directory_dialogs(self):
        for name, picker in [('firmware', self.app.pick_firmware), ('dest', self.app.pick_dest)]:
            path = self.folder / name
            path.mkdir()
            errors = []
            def finish():
                try:
                    self.root.tk.call('::tk::dialog::file::chooseDir::Done', '.__tk_choosedir', str(path))
                except Exception as e:
                    errors.append(str(e))
                    self.root.tk.setvar('::tk::Priv(selectFilePath)', '')
            timer = self.root.after(250, finish)
            try:
                picker()
            finally:
                self.root.after_cancel(timer)
            self.assertEqual(errors, [])
            self.assertEqual(self.app.vars[name].get(), str(path))

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux folder opener')
    def test_missing_host_fifo_reader_does_not_block_the_window(self):
        fifo = self.folder / 'opener'
        os.mkfifo(fifo)
        self.app.model.dest = str(self.folder)
        with mock.patch.dict(os.environ, {'KINGDOM_OPEN_FIFO': str(fifo)}), \
                mock.patch.object(self.gui.messagebox, 'showerror') as error:
            self.app.open_folder()
            error.assert_called_once()

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Linux folder opener')
    def test_open_folder_uses_available_file_manager(self):
        self.app.model.dest = str(self.folder)
        with mock.patch.dict(os.environ, {'KINGDOM_OPEN_FIFO': ''}), \
                mock.patch.object(self.gui.shutil, 'which', return_value='/usr/bin/xdg-open'), \
                mock.patch.object(self.gui.subprocess, 'Popen') as run:
            self.app.open_folder()
            self.assertEqual(run.call_args.args[0], ['xdg-open', str(self.folder)])


if __name__ == '__main__':
    unittest.main()
