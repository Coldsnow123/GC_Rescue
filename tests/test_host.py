"""v2下行/原JustFloat上行测试；无需串口硬件或pyserial。"""
import binascii
import contextlib
import io
import random
import struct
import sys
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import c03d_host as h


def telemetry(seq=-1, cmd=0, status=-1, sample=0, tick=10000, armed=0):
    v=[0.0]*32
    v[19]=h._board_uptime(tick)
    v[20]=armed
    v[21:24]=[seq,cmd,status]
    v[27:32]=[1,3030,1,sample,0]
    return h.encode_channels(v)


class FakeSerial:
    baudrate=921600
    def __init__(self, initial=True, reply=True, status=0, fragment=132):
        self.data=bytearray(telemetry() if initial else b'')
        self.reply,self.status,self.fragment=reply,status,fragment
        self.sample=0
        self.writes=[]
        self.armed=0
    @property
    def in_waiting(self):
        return len(self.data)
    def read(self,n):
        n=min(n,self.fragment)
        result=bytes(self.data[:n]);del self.data[:n]
        return result
    def write(self,frame):
        cmd,seq,payload=h.decode_command(frame)
        self.writes.append(frame)
        if cmd==h.RUN:self.armed=1
        if cmd==h.STOP:self.armed=0
        if self.reply:
            self.sample=(self.sample+1)&65535
            self.data.extend(telemetry(seq,cmd,self.status,self.sample,armed=self.armed))
        return len(frame)
    def reset_input_buffer(self):pass
    def reset_output_buffer(self):pass
    def __enter__(self):return self
    def __exit__(self,*args):return False


class ProtocolTests(unittest.TestCase):
    def test_crc_vector_and_layout(self):
        self.assertEqual(binascii.crc_hqx(b'123456789',65535),0x29b1)
        for cmd in (h.HELLO,h.STOP,h.GET_STATUS):
            frame=h.build_command(cmd,42)
            self.assertEqual(len(frame),10)
            self.assertEqual(h.decode_command(frame),(cmd,42,b''))
        frame=h.build_command(h.SET_PWM,3,500.5,250.25,session=123,deadline=10250)
        self.assertEqual(len(frame),26)
        self.assertEqual(frame[:8],bytes.fromhex('A5 5A 02 07 10 00 03 00'))
        self.assertEqual(h.decode_command(frame)[2],struct.pack('<IIff',123,10250,500.5,250.25))
        for bit in range(len(frame)*8):
            bad=bytearray(frame);bad[bit//8]^=1<<(bit%8)
            with self.assertRaises(ValueError):h.decode_command(bad)

    def test_argument_validation(self):
        for a,b in ((-0.1,0),(1000.001,0),(0,float('inf')),(float('nan'),0)):
            with self.assertRaises(ValueError):h.build_command(h.SET_PWM,1,a,b,session=1,deadline=20)
        for seq in (-1,65536,1.5,True):
            with self.assertRaises(ValueError):h.build_command(h.STOP,seq)
        for cmd in (h.OPEN_SESSION,h.RUN,h.SET_SPEED,h.SET_PI,h.SET_PWM):
            with self.assertRaises(ValueError):h.build_command(cmd,1)
        self.assertEqual(h.decode_command(h.build_command(h.SET_PWM,1,0.125,1000,session=1,deadline=0))[2][-8:],struct.pack('<ff',.125,1000))

    def test_speed_without_business_cap_and_float32_range(self):
        for a,b in ((101,-101),(260,-300),(1200,-2000),(h.FLOAT32_MAX,-h.FLOAT32_MAX)):
            frame=h.build_command(h.SET_SPEED,3,a,b,session=12,deadline=200)
            self.assertEqual(struct.unpack('<IIff',h.decode_command(frame)[2]),(12,200,a,b))
        for a in (float('nan'),float('inf'),-float('inf'),1e100,-1e100,h.FLOAT32_MAX*1.0001):
            with self.assertRaises(ValueError):
                h.build_command(h.SET_SPEED,3,a,0,session=12,deadline=200)
        serial=FakeSerial();client=h.C30DClient(serial);client.arm();client.send_speed(260,-300)
        self.assertEqual(struct.unpack('<IIff',h.decode_command(serial.writes[-1])[2])[-2:],(260,-300))
        client.send_pwm(900,90)
        self.assertEqual(struct.unpack('<IIff',h.decode_command(serial.writes[-1])[2])[-2:],(900,90))

    def test_original_uplink_layout_and_fragmentation(self):
        rng=random.Random(3030);decoder=h.StreamDecoder()
        stream=b''.join(b'noise'+telemetry(sample=i) for i in range(300));frames=[]
        while stream:
            count=rng.randrange(1,201);frames.extend(decoder.feed(stream[:count]));stream=stream[count:]
            self.assertLess(len(decoder.buffer),132)
        self.assertEqual([int(v[30]) for v in frames],list(range(300)))
        self.assertEqual(frames[-1][28:30],(3030.0,1.0))
        self.assertEqual(len(telemetry()),132)

    def test_uptime_inverse_boundaries_and_random(self):
        ticks=[0,1,999,10000,2**24-1,2**24,2**24+1,2**31-1,2**31,2**32-2,2**32-1]
        rng=random.Random(42);ticks += [rng.randrange(2**32) for _ in range(1000)]
        for tick in ticks:
            value=h._board_uptime(tick);lo,hi=h.uptime_tick_bounds(value)
            self.assertLessEqual(lo,tick);self.assertGreaterEqual(hi,tick)
            self.assertEqual(h._board_uptime(lo),value);self.assertEqual(h._board_uptime(hi),value)
            if lo:self.assertLess(h._board_uptime(lo-1),value)
            if hi<2**32-1:self.assertGreater(h._board_uptime(hi+1),value)

    def test_coarse_or_stale_telemetry_refuses_target(self):
        client=h.C30DClient(FakeSerial())
        client.poll()
        with mock.patch.object(h.time,'monotonic',return_value=client.latest_at+0.3):
            with self.assertRaises(TimeoutError):client._deadline()
        v=h.decode_frame(telemetry(tick=2**32-1000),32)
        client.latest=h.Telemetry(v);client.latest_at=time.monotonic()
        with self.assertRaises(TimeoutError):client._deadline()

    def test_deadline_does_not_move_forward_with_host_time(self):
        client=h.C30DClient(FakeSerial());client.poll()
        first=client._deadline()
        with mock.patch.object(h.time,'monotonic',return_value=client.latest_at+0.05):
            self.assertEqual(client._deadline(),first)
        self.assertLessEqual(first,10000+250)

    def test_handshake_arm_stream_stop_and_sequence_wrap(self):
        serial=FakeSerial(fragment=7);client=h.C30DClient(serial)
        client.sequence=65533;client.arm()
        self.assertTrue(client.may_control)
        seq=client.send_pwm(500.5,250.25)
        self.assertEqual(seq,1) # HELLO=65534 OPEN=65535 RUN=0 TARGET=1
        self.assertEqual(h.decode_command(serial.writes[-1])[0],h.SET_PWM)
        self.assertEqual(client.stop().ack[1:],(h.STOP,0))
        self.assertIsNone(client.session)
        self.assertEqual([h.decode_command(f)[0] for f in serial.writes],
                         [h.HELLO,h.OPEN_SESSION,h.RUN,h.SET_PWM,h.STOP])

    def test_stream_does_not_wait_for_ack(self):
        serial=FakeSerial();client=h.C30DClient(serial);client.arm();serial.reply=False
        with mock.patch.object(client,'_wait_ack',side_effect=AssertionError('stream waited')):
            client.send_speed(20,-20)
        self.assertEqual(h.decode_command(serial.writes[-1])[0],h.SET_SPEED)

    def test_setters_never_arm_implicitly(self):
        serial=FakeSerial();client=h.C30DClient(serial)
        for method in (client.set_pwm,client.send_pwm,client.set_speed,client.send_speed):
            with self.assertRaises(RuntimeError):method(20,20)
        self.assertEqual(serial.writes,[])

    def test_ack_timeout_does_not_retry(self):
        serial=FakeSerial(reply=False);client=h.C30DClient(serial,ack_timeout=.05)
        with self.assertRaises(TimeoutError):client.request(h.HELLO)
        self.assertEqual(len(serial.writes),1)

    def test_busy_session_does_not_stop_other_owner(self):
        serial=FakeSerial();client=h.C30DClient(serial)
        original=serial.write
        def write(frame):
            serial.status=7 if h.decode_command(frame)[0]==h.OPEN_SESSION else 0
            return original(frame)
        serial.write=write
        with self.assertRaises(RuntimeError):client.arm()
        self.assertFalse(client.may_control)
        self.assertIsNone(client.session)

    def test_stop_without_initial_telemetry(self):
        serial=FakeSerial(initial=False);packet=h.C30DClient(serial).stop()
        self.assertEqual(packet.ack[1:],(h.STOP,0))
        self.assertEqual(len(serial.writes),1)

    def test_reboot_revokes_host_session_no_automatic_run(self):
        serial=FakeSerial();client=h.C30DClient(serial);client.arm()
        serial.data.extend(telemetry(sample=0,tick=0))
        client.poll();self.assertIsNone(client.session)
        count=len(serial.writes)
        with self.assertRaises(RuntimeError):client.send_pwm(20,20)
        self.assertEqual(count,len(serial.writes))

    def test_repeated_telemetry_does_not_refresh_freshness(self):
        serial=FakeSerial();client=h.C30DClient(serial);client.poll();received=client.latest_at
        serial.data.extend(telemetry())
        with mock.patch.object(h.time,'monotonic',return_value=received+5):client.poll()
        self.assertEqual(client.latest_at,received)

    def test_second_poll_reboot_cannot_send_old_session(self):
        serial=FakeSerial();client=h.C30DClient(serial);client.arm()
        original=client.poll
        polls=[0]
        def poll():
            polls[0]+=1
            if polls[0]==2:
                serial.data.extend(telemetry(sample=0,tick=0))
            return original()
        count=len(serial.writes)
        with mock.patch.object(client,'poll',side_effect=poll):
            with self.assertRaises(RuntimeError):client.send_pwm(20,20)
        self.assertEqual(count,len(serial.writes))

    def test_negative_ack_or_disarm_stops_stream(self):
        for armed,status in ((0,0),(1,5)):
            serial=FakeSerial();client=h.C30DClient(serial);client.arm()
            serial.data.extend(telemetry(seq=4,cmd=h.SET_PWM,status=status,sample=4,armed=armed))
            count=len(serial.writes)
            with self.assertRaises(RuntimeError):client.send_pwm(20,20)
            self.assertEqual(count,len(serial.writes))

    def test_cancel_during_ack_and_stop_remains_available(self):
        serial=FakeSerial(reply=False);client=h.C30DClient(serial)
        client.cancelled=lambda:True
        with self.assertRaises(InterruptedError):client.request(h.HELLO)
        self.assertTrue(client.stop_best_effort())
        self.assertEqual([h.decode_command(f)[0] for f in serial.writes],[h.STOP])

    def test_hex_cli_requires_session_and_clock_for_motion(self):
        out=io.StringIO()
        with contextlib.redirect_stdout(out):self.assertEqual(h.main(['--hex','stop']),0)
        self.assertEqual(bytes.fromhex(out.getvalue()),h.build_command(h.STOP,1))
        with contextlib.redirect_stderr(io.StringIO()):self.assertEqual(h.main(['--hex','pwm','500.5','250.25']),1)

    def test_stream_cli_opens_runs_streams_and_stops(self):
        serial=FakeSerial();clock=[0.0]
        with mock.patch.dict(sys.modules,{'serial':SimpleNamespace(Serial=lambda *a,**k:serial)}), \
             mock.patch.object(h.time,'monotonic',side_effect=lambda:clock[0]), \
             mock.patch.object(h.time,'sleep',side_effect=lambda s:clock.__setitem__(0,clock[0]+s)), \
             contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(h.main(['--port','TEST','--duration','.11','pwm','500.5','250.25']),0)
        cmds=[h.decode_command(f)[0] for f in serial.writes]
        self.assertEqual(cmds[:3],[h.HELLO,h.OPEN_SESSION,h.RUN]);self.assertEqual(cmds[-1],h.STOP)
        self.assertGreaterEqual(cmds.count(h.SET_PWM),2)


if __name__=='__main__':unittest.main()
