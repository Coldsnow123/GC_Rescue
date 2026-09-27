"""低频事件自动留档：磁盘写入独立线程，不占用串口目标续期线程。"""
from datetime import datetime
import json
from pathlib import Path
import queue
import threading
import uuid


class EventLog:
    def __init__(self, directory):
        name = datetime.now().strftime("events-%Y%m%d-%H%M%S-") + uuid.uuid4().hex[:8] + ".jsonl"
        self.path = Path(directory) / name
        self.error = ""
        self.pending = queue.Queue(maxsize=1024)
        self.closing = threading.Event()
        self.thread = threading.Thread(target=self._write_events, name="C03D-events", daemon=True)
        self.thread.start()

    def append(self, event):
        if self.closing.is_set() or self.error:
            return
        try:
            self.pending.put_nowait(event)
        except queue.Full:
            self.error = "事件日志队列已满，后续日志未保存"

    def _write_events(self):
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            # 独占新建，每行立即flush；不覆盖以前的测试记录。
            with self.path.open("x", encoding="utf-8", buffering=1) as file:
                while not self.closing.is_set() or not self.pending.empty():
                    try:
                        event = self.pending.get(timeout=.05)
                    except queue.Empty:
                        continue
                    file.write(json.dumps(event, ensure_ascii=False, allow_nan=False) + "\n")
        except (OSError, ValueError) as exc:
            self.error = "事件日志保存失败：" + str(exc)

    def close(self):
        self.closing.set()
        self.thread.join(timeout=1)
        return not self.thread.is_alive()
