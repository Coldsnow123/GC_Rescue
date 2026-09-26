"""直接双击或点击运行，无需参数；自动打开本机网页上位机。"""
from pathlib import Path
import sys
import traceback

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / 'tools'))

if __name__ == '__main__':
    try:
        from c03d_web import main
        main()
    except Exception:
        message = traceback.format_exc()
        try:
            log = ROOT / 'build' / 'logs' / 'studio-startup-error.log'
            log.parent.mkdir(parents=True, exist_ok=True)
            log.write_text(message, encoding='utf-8')
            import tkinter as tk
            from tkinter import messagebox
            root = tk.Tk();root.withdraw()
            messagebox.showerror('上位机启动失败', f'启动错误已保存到：{log}\n\n{message[-1500:]}')
            root.destroy()
        except Exception:
            print(message)
            input('按回车关闭')
