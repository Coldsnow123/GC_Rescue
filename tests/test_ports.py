"""端口枚举回归，不打开串口。"""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from c03d_ports import PortScanner


class PortScannerTests(unittest.TestCase):
    def test_merge_metadata_case_and_natural_sort(self):
        result=PortScanner([
            ('pyserial',lambda:[dict(device='COM10',description='USB',hwid='A'),dict(device='COM2',description='Bluetooth')]),
            ('system',lambda:[dict(device='com2'),dict(device='COM3')])],interval=0).scan()
        self.assertEqual([p['device'] for p in result['ports']],['COM2','COM3','COM10'])
        self.assertEqual(result['ports'][0]['description'],'Bluetooth')
        self.assertEqual(result['ports'][0]['sources'],['pyserial','system'])

    def test_failed_source_still_returns_fallback(self):
        def broken(): raise OSError('temporary failure')
        result=PortScanner([('primary',broken),('fallback',lambda:[dict(device='COM7')])],interval=0).scan()
        self.assertTrue(result['ok']);self.assertEqual(result['ports'][0]['device'],'COM7')
        self.assertTrue(result['warnings'])

    def test_retry_recovers_and_removes_warning(self):
        calls=[]
        def intermittent():
            calls.append(1)
            if len(calls)==1: raise OSError('not ready')
            return [dict(device='COM9')]
        result=PortScanner([('test',intermittent)],interval=0).scan()
        self.assertEqual(result['warnings'],[]);self.assertEqual(result['ports'][0]['device'],'COM9')

    def test_short_cache_not_historical_devices(self):
        current=[dict(device='COM1')]
        scanner=PortScanner([('test',lambda:list(current))],rounds=1,interval=0)
        self.assertEqual(scanner.scan()['ports'][0]['device'],'COM1')
        current[:]=[dict(device='COM7')]
        self.assertEqual(scanner.scan()['ports'][0]['device'],'COM1')
        scanner.cached_at-=1
        self.assertEqual(scanner.scan()['ports'][0]['device'],'COM7')

    def test_empty_is_distinct_from_failure(self):
        def broken(): raise ImportError('serial')
        empty=PortScanner([('test',lambda:[])],interval=0).scan()
        failed=PortScanner([('pyserial',broken)],interval=0).scan()
        self.assertTrue(empty['ok']);self.assertFalse(failed['ok'])
        self.assertTrue(failed['warnings'])

    def test_linux_names_case_sensitive(self):
        result=PortScanner([('test',lambda:[dict(device='/dev/ttyUSB10'),dict(device='/dev/ttyUSB2')])],interval=0).scan()
        self.assertEqual([p['device'] for p in result['ports']],['/dev/ttyUSB2','/dev/ttyUSB10'])


if __name__=='__main__': unittest.main()
