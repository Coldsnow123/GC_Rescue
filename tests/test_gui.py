"""Qt离线集成测试与渲染；不打开实物串口。"""
import os
os.environ.setdefault('QT_QPA_PLATFORM','offscreen')
from pathlib import Path
import sys
import tempfile
import time
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from PySide6.QtCore import QSettings,Qt
from PySide6.QtTest import QTest
from PySide6.QtGui import QFontDatabase
from c03d_gui import QApplication,MainWindow,ROOT


class GuiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app=QApplication.instance() or QApplication([])
        cls.app.setStyle('Fusion')
        # Windows offscreen平台没有系统字体数据库；显式载入本机字体供渲染验收。
        for name in ('msyh.ttc','msyhbd.ttc','segoeui.ttf','consola.ttf'):
            path=Path(r'C:\Windows\Fonts')/name
            if path.exists():QFontDatabase.addApplicationFont(str(path))

    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.w=MainWindow()
        self.w.settings=QSettings(str(Path(self.temp.name)/'test.ini'),QSettings.Format.IniFormat)
        self.w.show()
        self.w.baud.setCurrentText('921600');self.w.ttl.setValue(250)
        self.w.connect_demo();self.pump(.2)

    def tearDown(self):
        self.w.close();self.app.processEvents();self.temp.cleanup()
        self.assertFalse(self.w.engine.thread.is_alive())

    def pump(self,seconds):
        until=time.monotonic()+seconds
        while time.monotonic()<until:
            self.app.processEvents();time.sleep(.004)

    def wait_for(self,predicate,timeout=1):
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            self.pump(.02)
            if predicate():return
        self.fail('condition not reached: '+repr(self.w.snapshot))

    def test_connect_and_render_tabs(self):
        self.assertTrue(self.w.snapshot['connected'])
        self.assertFalse(self.w.snapshot['controlling'])
        self.assertFalse(self.w.start_btn.isEnabled())
        self.assertEqual(self.w.tabs.count(),6)
        self.assertEqual(self.w.table.item(28,3).text(),'3030')
        out=ROOT/'build'/'tests';out.mkdir(parents=True,exist_ok=True)
        for i,name in enumerate(('overview','imu','navigation','channels','diagnostics','help')):
            self.w.tabs.setCurrentIndex(i);self.pump(.04)
            self.assertTrue(self.w.grab().save(str(out/f'gui-{name}.png')))
        self.w.resize(980,700);self.w.tabs.setCurrentIndex(0);self.pump(.08)
        self.assertTrue(self.w.grab().save(str(out/'gui-compact.png')))

    def test_pwm_start_change_stop_by_escape(self):
        self.w.mode.setCurrentIndex(1);self.w.a.setValue(500.5);self.w.b.setValue(250.25)
        self.w.duration.setValue(5);self.w.confirm.setChecked(True)
        self.w.start_btn.click()
        self.wait_for(lambda:self.w.snapshot.get('controlling'))
        self.assertEqual(self.w.engine.serial.target,[500.5,250.25])
        self.w.a.setValue(125.125);self.w.b.setValue(0);self.w.apply_btn.click()
        self.wait_for(lambda:self.w.engine.serial.target==[125.125,0])
        QTest.keyClick(self.w,Qt.Key.Key_Escape)
        self.wait_for(lambda:not self.w.snapshot.get('controlling') and not self.w.engine.serial.armed)
        self.assertFalse(self.w.confirm.isChecked())

    def test_config_roundtrip_never_arms(self):
        config=self.w.config();config.update(mode=1,a=600.125,b=300.25)
        self.w.apply_config(config)
        self.assertEqual(self.w.a.value(),600.125)
        self.assertFalse(self.w.snapshot['controlling'])
        self.assertFalse(self.w.confirm.isChecked())
        config['a']=float('nan')
        with self.assertRaises(ValueError):self.w.apply_config(config)

    def test_speed_above_100_and_config_import(self):
        config=self.w.config();config.update(mode=0,a=260,b=-300)
        self.w.apply_config(config)
        self.assertEqual(self.w.a.value(),260);self.assertEqual(self.w.b.value(),-300)
        self.assertEqual(self.w.target_mps[0].text(),"0.8849 m/s")
        self.assertEqual(self.w.target_mps[1].text(),"-1.0210 m/s")
        self.w.confirm.setChecked(True);self.w.start_btn.click()
        self.wait_for(lambda:self.w.snapshot.get('controlling'))
        self.assertEqual(self.w.engine.serial.target,[260,-300])

    def test_window_close_stops_active_motion(self):
        self.w.confirm.setChecked(True);self.w.start_btn.click()
        self.wait_for(lambda:self.w.snapshot.get('controlling'))
        serial=self.w.engine.serial;self.w.close();self.app.processEvents()
        self.assertFalse(serial.armed);self.assertTrue(serial.closed)

    def test_position_speed_above_300_config_and_send(self):
        config=self.w.config();config.update(mode=2,a=.5,b=.5,max_rpm=600)
        self.w.apply_config(config)
        self.assertEqual(self.w.position_max.value(),600)
        self.w.confirm.setChecked(True);self.w.start_btn.click()
        self.wait_for(lambda:self.w.snapshot.get('controlling'))
        self.assertEqual(self.w.engine.serial.distance_task[-1],600)

    def test_position_panel_start_stop_complete(self):
        self.w.mode.setCurrentIndex(2)
        self.assertTrue(self.w.position_max.isVisible())
        self.assertFalse(self.w.duration.isVisible())
        self.w.a.setValue(.5);self.w.b.setValue(-.5);self.w.position_max.setValue(45)
        self.w.confirm.setChecked(True);self.w.start_btn.click()
        self.wait_for(lambda:self.w.snapshot.get('controlling'))
        self.assertFalse(self.w.apply_btn.isEnabled());self.assertFalse(self.w.mode.isEnabled())
        self.assertIn('0.500',self.w.position_result.text())
        out=ROOT/'build'/'tests';out.mkdir(parents=True,exist_ok=True)
        self.assertTrue(self.w.grab().save(str(out/'gui-position.png')))
        self.w.zero_btn.click()
        self.wait_for(lambda:not self.w.snapshot.get('controlling'))
        self.assertIn('已中止',self.w.position_result.text())
        self.w.a.setValue(.015);self.w.b.setValue(0)
        self.w.confirm.setChecked(True);self.w.start_btn.click()
        self.wait_for(lambda:'已到位' in self.w.position_result.text(),timeout=3)
        self.assertFalse(self.w.confirm.isChecked())
        self.assertFalse(self.w.engine.serial.armed)
        config=self.w.config();self.w.mode.setCurrentIndex(0);self.w.apply_config(config)
        self.assertEqual(self.w.mode.currentIndex(),2)
        self.assertEqual(self.w.position_max.value(),45)


if __name__=='__main__':unittest.main()
