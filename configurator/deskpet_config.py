# -*- coding: utf-8 -*-
"""
DeskPet 配置器 —— 编辑 SD 卡里的 deskpet.json（所有可调参数）。
用法：把 SD 卡插到电脑读卡器 → 运行本程序 → 自动找到/打开 deskpet.json →
      改好参数 → 保存 → SD 卡插回开发板按 RST 生效。
"""
import json, os, string, struct, tkinter as tk
from tkinter import ttk, filedialog, messagebox, colorchooser
try:
    from PIL import Image
    HAS_PIL = True
except Exception:
    HAS_PIL = False

DEFAULTS = {
    "wifi_ssid": "", "wifi_pass": "", "ark_key": "", "llm_endpoint": "ep-20260520020123-t24jc",
    "volc_app": "", "volc_token": "", "pet_name": "豆豆",
    "speaker": "zh_female_wanwanxiaohe_moon_bigtts",
    "tts_resource": "volc.service_type.10029",
    "persona": "", "reply_style": "2~4句、口语化、有想法和小幽默，自然别啰嗦",
    "mem_rounds": 4,
    "wake_word": "nihaoxiaozhi",
    "sample_rate": 16000, "spk_vol": 24, "mic_gain": 8, "wake_enable": True,
    "vad_trail_ms": 700, "vad_max_ms": 10000, "vad_giveup_ms": 3000,
    "eye_color": "07FF", "eye_size_pct": 28, "eye_blink": True, "eye_idle": True,
}
VOICES = [
    # —— 旧版 moon_bigtts（之前用的，保留）——
    ("zh_female_wanwanxiaohe_moon_bigtts", "湾湾小何"),
    ("zh_female_sajiaonvyou_moon_bigtts", "撒娇女友"),
    # —— 2.0 uranus_bigtts（情感/指令/ASMR）——
    ("zh_female_vv_uranus_bigtts", "Vivi 2.0"),
    ("zh_female_xiaohe_uranus_bigtts", "小何 2.0"),
    ("zh_male_m191_uranus_bigtts", "云舟 2.0"),
    ("zh_male_taocheng_uranus_bigtts", "小天 2.0"),
    ("zh_male_liufei_uranus_bigtts", "刘飞 2.0"),
    ("zh_female_sophie_uranus_bigtts", "魅力苏菲 2.0"),
    ("zh_female_qingxinnvsheng_uranus_bigtts", "清新女声 2.0"),
    ("zh_female_cancan_uranus_bigtts", "知性灿灿 2.0"),
    ("zh_female_sajiaoxuemei_uranus_bigtts", "撒娇学妹 2.0"),
    ("zh_female_tianmeixiaoyuan_uranus_bigtts", "甜美小源 2.0"),
    ("zh_female_tianmeitaozi_uranus_bigtts", "甜美桃子 2.0"),
    ("zh_female_shuangkuaisisi_uranus_bigtts", "爽快思思 2.0"),
    ("zh_female_peiqi_uranus_bigtts", "佩奇猪 2.0"),
    ("zh_female_linjianvhai_uranus_bigtts", "邻家女孩 2.0"),
    ("zh_male_shaonianzixin_uranus_bigtts", "少年梓辛/Brayan 2.0"),
    ("zh_male_sunwukong_uranus_bigtts", "猴哥 2.0"),
    ("zh_female_yingyujiaoxue_uranus_bigtts", "Tina老师 2.0"),
    ("zh_female_kefunvsheng_uranus_bigtts", "暖阳女声 2.0"),
    ("zh_female_xiaoxue_uranus_bigtts", "儿童绘本 2.0"),
    ("zh_male_dayi_uranus_bigtts", "大壹 2.0"),
    ("zh_female_mizai_uranus_bigtts", "黑猫侦探社咪仔 2.0"),
    ("zh_female_jitangnv_uranus_bigtts", "鸡汤女 2.0"),
    ("zh_female_meilinvyou_uranus_bigtts", "魅力女友 2.0"),
    ("zh_female_liuchangnv_uranus_bigtts", "流畅女声 2.0"),
    ("zh_male_ruyayichen_uranus_bigtts", "儒雅逸辰 2.0"),
    ("en_male_tim_uranus_bigtts", "Tim(英)"),
    ("en_female_dacey_uranus_bigtts", "Dacey(英)"),
    ("en_female_stokie_uranus_bigtts", "Stokie(英)"),
    ("zh_female_wenroumama_uranus_bigtts", "温柔妈妈 2.0"),
    ("zh_male_jieshuoxiaoming_uranus_bigtts", "解说小明 2.0"),
    ("zh_female_tvbnv_uranus_bigtts", "TVB女声 2.0"),
    ("zh_male_yizhipiannan_uranus_bigtts", "译制片男 2.0"),
    ("zh_female_qiaopinv_uranus_bigtts", "俏皮女声 2.0"),
    ("zh_female_zhishuaiyingzi_uranus_bigtts", "直率英子 2.0"),
    ("zh_male_linjiananhai_uranus_bigtts", "邻家男孩 2.0"),
    ("zh_male_silang_uranus_bigtts", "四郎 2.0"),
    ("zh_male_ruyaqingnian_uranus_bigtts", "儒雅青年 2.0"),
    ("zh_male_qingcang_uranus_bigtts", "擎苍 2.0"),
    ("zh_male_xionger_uranus_bigtts", "熊二 2.0"),
    ("zh_female_yingtaowanzi_uranus_bigtts", "樱桃丸子 2.0"),
    ("zh_male_wennuanahu_uranus_bigtts", "温暖阿虎/Alvin 2.0"),
    ("zh_male_naiqimengwa_uranus_bigtts", "奶气萌娃 2.0"),
    ("zh_female_popo_uranus_bigtts", "婆婆 2.0"),
    ("zh_female_gaolengyujie_uranus_bigtts", "高冷御姐 2.0"),
    ("zh_male_aojiaobazong_uranus_bigtts", "傲娇霸总 2.0"),
    ("zh_male_lanyinmianbao_uranus_bigtts", "懒音绵宝 2.0"),
    ("zh_male_fanjuanqingnian_uranus_bigtts", "反卷青年 2.0"),
    ("zh_female_wenroushunv_uranus_bigtts", "温柔淑女 2.0"),
    ("zh_female_gufengshaoyu_uranus_bigtts", "古风少御 2.0"),
    ("zh_male_huolixiaoge_uranus_bigtts", "活力小哥 2.0"),
    ("zh_male_baqiqingshu_uranus_bigtts", "霸气青叔 2.0"),
    ("zh_male_xuanyijieshuo_uranus_bigtts", "悬疑解说 2.0"),
    ("zh_female_mengyatou_uranus_bigtts", "萌丫头/Cutey 2.0"),
    ("zh_female_tiexinnvsheng_uranus_bigtts", "贴心女声/Candy 2.0"),
    ("zh_female_jitangmei_uranus_bigtts", "鸡汤妹妹/Hope 2.0"),
    ("zh_male_cixingjieshuonan_uranus_bigtts", "磁性解说男声/Morgan 2.0"),
    ("zh_male_liangsangmengzai_uranus_bigtts", "亮嗓萌仔 2.0"),
    ("zh_female_kailangjiejie_uranus_bigtts", "开朗姐姐 2.0"),
    ("zh_male_gaolengchenwen_uranus_bigtts", "高冷沉稳 2.0"),
    ("zh_male_shenyeboke_uranus_bigtts", "深夜播客 2.0"),
    ("zh_male_lubanqihao_uranus_bigtts", "鲁班七号 2.0"),
    ("zh_female_jiaochuannv_uranus_bigtts", "娇喘女声 2.0"),
    ("zh_female_linxiao_uranus_bigtts", "林潇 2.0"),
    ("zh_female_lingling_uranus_bigtts", "玲玲姐姐 2.0"),
    ("zh_female_chunribu_uranus_bigtts", "春日部姐姐 2.0"),
    ("zh_male_tangseng_uranus_bigtts", "唐僧 2.0"),
    ("zh_male_zhuangzhou_uranus_bigtts", "庄周 2.0"),
    ("zh_male_kailangdidi_uranus_bigtts", "开朗弟弟 2.0"),
    ("zh_male_zhubajie_uranus_bigtts", "猪八戒 2.0"),
    ("zh_female_ganmaodianyin_uranus_bigtts", "感冒电音姐姐 2.0"),
    ("zh_female_chanmeinv_uranus_bigtts", "谄媚女声 2.0"),
    ("zh_female_nvleishen_uranus_bigtts", "女雷神 2.0"),
    ("zh_female_qinqienv_uranus_bigtts", "亲切女声 2.0"),
    ("zh_male_kuailexiaodong_uranus_bigtts", "快乐小东 2.0"),
    ("zh_male_kailangxuezhang_uranus_bigtts", "开朗学长 2.0"),
    ("zh_male_youyoujunzi_uranus_bigtts", "悠悠君子 2.0"),
    ("zh_female_wenjingmaomao_uranus_bigtts", "文静毛毛 2.0"),
    ("zh_female_zhixingnv_uranus_bigtts", "知性女声 2.0"),
    ("zh_male_qingshuangnanda_uranus_bigtts", "清爽男大 2.0"),
    ("zh_male_yuanboxiaoshu_uranus_bigtts", "渊博小叔 2.0"),
    ("zh_male_yangguangqingnian_uranus_bigtts", "阳光青年 2.0"),
    ("zh_female_qingchezizi_uranus_bigtts", "清澈梓梓 2.0"),
    ("zh_female_tianmeiyueyue_uranus_bigtts", "甜美悦悦 2.0"),
    ("zh_female_xinlingjitang_uranus_bigtts", "心灵鸡汤 2.0"),
    ("zh_male_wenrouxiaoge_uranus_bigtts", "温柔小哥 2.0"),
    ("zh_female_roumeinvyou_uranus_bigtts", "柔美女友 2.0"),
    ("zh_male_dongfanghaoran_uranus_bigtts", "东方浩然 2.0"),
    ("zh_female_wenrouxiaoya_uranus_bigtts", "温柔小雅 2.0"),
    ("zh_male_tiancaitongsheng_uranus_bigtts", "天才童声 2.0"),
    ("zh_female_wuzetian_uranus_bigtts", "武则天 2.0"),
    ("zh_female_gujie_uranus_bigtts", "顾姐 2.0"),
    ("zh_male_guanggaojieshuo_uranus_bigtts", "广告解说 2.0"),
    ("zh_female_shaoergushi_uranus_bigtts", "少儿故事 2.0"),
    # —— 角色扮演 saturn _tob ——
    ("saturn_zh_female_tiaopigongzhu_tob", "调皮公主"),
    ("saturn_zh_male_shuanglangshaonian_tob", "爽朗少年"),
    ("saturn_zh_male_tiancaitongzhuo_tob", "天才同桌"),
    ("saturn_zh_female_cancan_tob", "知性灿灿(saturn)"),
    ("saturn_zh_female_aojiaonvyou_tob", "傲娇女友 2.0"),
    ("saturn_zh_female_bingjiaojiejie_tob", "病娇姐姐 2.0"),
    ("saturn_zh_female_chengshujiejie_tob", "成熟姐姐 2.0"),
    ("saturn_zh_female_keainvsheng_tob", "可爱女生 2.0"),
    ("saturn_zh_female_nuanxinxuejie_tob", "暖心学姐 2.0"),
    ("saturn_zh_female_tiexinnvyou_tob", "贴心女友 2.0"),
    ("saturn_zh_female_wenrouwenya_tob", "温柔文雅 2.0"),
    ("saturn_zh_female_wumeiyujie_tob", "妩媚御姐 2.0"),
    ("saturn_zh_female_xingganyujie_tob", "性感御姐 2.0"),
    ("saturn_zh_male_aiqilingren_tob", "傲气凌人 2.0"),
    ("saturn_zh_male_aojiaogongzi_tob", "傲娇公子 2.0"),
    ("saturn_zh_male_aojiaojingying_tob", "傲娇精英 2.0"),
    ("saturn_zh_male_aomanshaoye_tob", "傲慢少爷 2.0"),
    ("saturn_zh_male_badaoshaoye_tob", "霸道少爷 2.0"),
    ("saturn_zh_male_bingjiaobailian_tob", "病娇白莲 2.0"),
    ("saturn_zh_male_bujiqingnian_tob", "不羁青年 2.0"),
    ("saturn_zh_male_chengshuzongcai_tob", "成熟总裁 2.0"),
    ("saturn_zh_male_cixingnansang_tob", "磁性男嗓 2.0"),
    ("saturn_zh_male_cujingnanyou_tob", "醋精男友 2.0"),
    ("saturn_zh_male_fengfashaonian_tob", "风发少年 2.0"),
    ("saturn_zh_male_fuheigongzi_tob", "腹黑公子 2.0"),
    # —— 客服 saturn _cs_tob ——
    ("saturn_zh_female_qingyingduoduo_cs_tob", "轻盈朵朵 2.0(客服)"),
    ("saturn_zh_female_wenwanshanshan_cs_tob", "温婉珊珊 2.0(客服)"),
    ("saturn_zh_female_reqingaina_cs_tob", "热情艾娜 2.0(客服)"),
    ("saturn_zh_male_qingxinmumu_cs_tob", "清新沐沐 2.0(客服)"),
]
VOICE_DISPLAY = ["%s  ·  %s" % (name, vid) for vid, name in VOICES]
ID2DISP = {vid: "%s  ·  %s" % (name, vid) for vid, name in VOICES}

# 唤醒词(已烧进 model 分区的4个;换别的要重烧固件) keyword -> 中文
WAKE = [
    ("nihaoxiaozhi", "你好小智"),
    ("nihaodongdong", "你好东东"),
    ("xiaoaitongxue", "小爱同学"),
    ("miaomiaotongxue", "喵喵同学"),
]
WAKE_DISPLAY = ["%s  ·  %s" % (name, kw) for kw, name in WAKE]
WK2DISP = {kw: "%s  ·  %s" % (name, kw) for kw, name in WAKE}
# 用"中文 · 关键词"显示、存关键词的字段
DISPLAY_MAP = {"speaker": ID2DISP, "wake_word": WK2DISP}
STYLES = ["1~2句、简短干脆", "2~4句、口语化、有想法和小幽默，自然别啰嗦", "详细耐心、像老师一样解释"]


def rgb565_to_rgb888(h):
    try:
        v = int(h, 16)
    except Exception:
        v = 0x07FF
    r = ((v >> 11) & 0x1F) << 3
    g = ((v >> 5) & 0x3F) << 2
    b = (v & 0x1F) << 3
    return r, g, b


def rgb888_to_rgb565_hex(r, g, b):
    v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    return "%04X" % v


class App:
    def __init__(self, root):
        self.root = root
        self.path = None
        self.data = dict(DEFAULTS)
        root.title("DeskPet 配置器")
        root.geometry("680x720")
        self.vars = {}

        top = ttk.Frame(root); top.pack(fill="x", padx=10, pady=6)
        ttk.Button(top, text="自动查找SD卡", command=self.autofind).pack(side="left")
        ttk.Button(top, text="打开…", command=self.open_file).pack(side="left", padx=4)
        ttk.Button(top, text="保存", command=self.save).pack(side="left", padx=4)
        ttk.Button(top, text="另存为…", command=self.save_as).pack(side="left", padx=4)
        self.path_lbl = ttk.Label(top, text="未打开文件", foreground="#888")
        self.path_lbl.pack(side="left", padx=8)

        # 可滚动区域(栏目多, 防止底部被截到屏幕外)
        outer = ttk.Frame(root); outer.pack(fill="both", expand=True)
        canvas = tk.Canvas(outer, highlightthickness=0)
        vsb = ttk.Scrollbar(outer, orient="vertical", command=canvas.yview)
        canvas.configure(yscrollcommand=vsb.set)
        vsb.pack(side="right", fill="y")
        canvas.pack(side="left", fill="both", expand=True)
        body = ttk.Frame(canvas, padding=(10, 0))
        win = canvas.create_window((0, 0), window=body, anchor="nw")
        canvas.bind("<Configure>", lambda e: canvas.itemconfigure(win, width=e.width))
        body.bind("<Configure>", lambda e: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind_all("<MouseWheel>", lambda e: canvas.yview_scroll(int(-e.delta / 120), "units"))

        # 网络/密钥
        f1 = ttk.LabelFrame(body, text="网络 / 密钥"); f1.pack(fill="x", pady=4)
        self._entry(f1, "WiFi 名称", "wifi_ssid")
        self._entry(f1, "WiFi 密码", "wifi_pass")
        self._entry(f1, "豆包 ARK Key", "ark_key")
        self._entry(f1, "LLM endpoint", "llm_endpoint")
        self._entry(f1, "火山 App ID", "volc_app")
        self._entry(f1, "火山 Access Token", "volc_token")

        # 对话
        f2 = ttk.LabelFrame(body, text="对话"); f2.pack(fill="x", pady=4)
        self._entry(f2, "桌宠名字(自称)", "pet_name")
        sp = self._combo(f2, "音色(点开选,直接切换)", "speaker", VOICE_DISPLAY)
        sp.bind("<<ComboboxSelected>>", lambda e: self._auto_resource())
        self._combo(f2, "TTS资源ID(选音色自动填)", "tts_resource",
                    ["volc.service_type.10029", "seed-tts-2.0", "seed-tts-1.0", "seed-tts-1.0-concurr"],
                    note="1.0音色(moon)=volc.service_type.10029; 2.0音色(uranus)/角色(saturn)=seed-tts-2.0。"
                         "2.0还需在火山开通'语音合成2.0字符版'计费商品,否则没声音。")
        self._text(f2, "人格(留空=默认豆豆)", "persona")
        self._combo(f2, "回复风格", "reply_style", STYLES)
        self._scale(f2, "记忆轮数(每轮一问一答)", "mem_rounds", 1, 12)

        # 音频
        f3 = ttk.LabelFrame(body, text="音频"); f3.pack(fill="x", pady=4)
        self._scale(f3, "喇叭音量", "spk_vol", 0, 33)
        self._scale(f3, "麦克风增益", "mic_gain", 0, 8)

        # 唤醒/VAD
        f4 = ttk.LabelFrame(body, text="唤醒 / 收音"); f4.pack(fill="x", pady=4)
        self._check(f4, "启用唤醒词", "wake_enable")
        self._combo(f4, "唤醒词", "wake_word", WAKE_DISPLAY,
                    note="仅这4个已烧进板子;换其它唤醒词需重烧固件(model分区)。")
        self._scale(f4, "停顿结束(ms)", "vad_trail_ms", 200, 2000)
        self._scale(f4, "最长录音(ms)", "vad_max_ms", 3000, 20000)
        self._scale(f4, "没说话放弃(ms)", "vad_giveup_ms", 1000, 8000)

        # 表情
        f5 = ttk.LabelFrame(body, text="表情(眼睛)"); f5.pack(fill="x", pady=4)
        self._color(f5, "眼睛颜色", "eye_color")
        self._scale(f5, "眼睛大小(%屏宽)", "eye_size_pct", 12, 45)
        self._check(f5, "自动眨眼", "eye_blink")
        self._check(f5, "idle 转动", "eye_idle")

        # 时钟背景图
        f6 = ttk.LabelFrame(body, text="时钟页背景图(320x240)"); f6.pack(fill="x", pady=4)
        fr = ttk.Frame(f6); fr.pack(fill="x", padx=8, pady=4)
        ttk.Button(fr, text="选择图片…", command=self._pick_bg).pack(side="left")
        ttk.Button(fr, text="清除背景", command=self._clear_bg).pack(side="left", padx=4)
        self.bg_lbl = ttk.Label(fr, text="(未设置)", foreground="#888")
        self.bg_lbl.pack(side="left", padx=8)
        if not HAS_PIL:
            ttk.Label(f6, text="未装 Pillow, 背景图功能不可用", foreground="#c00").pack(anchor="w", padx=10)

        self.autofind(silent=True)

    # ---- 时钟背景图 ----
    def _sd_dir(self):
        if self.path:
            return os.path.dirname(self.path)
        return None

    def _bg_status(self):
        d = self._sd_dir()
        if d and os.path.exists(os.path.join(d, "clockbg.bin")):
            self.bg_lbl.config(text="已设置 ✓", foreground="#070")
        else:
            self.bg_lbl.config(text="(未设置)", foreground="#888")

    def _pick_bg(self):
        if not HAS_PIL:
            messagebox.showerror("缺少 Pillow", "需要 Pillow 库才能转换图片")
            return
        d = self._sd_dir()
        if not d:
            messagebox.showinfo("提示", "请先“打开…”SD 上的 deskpet.json，确定要写到哪张卡")
            return
        p = filedialog.askopenfilename(filetypes=[("图片", "*.jpg *.jpeg *.png *.bmp *.gif"), ("所有", "*.*")])
        if not p:
            return
        try:
            im = Image.open(p).convert("RGB")
            # 裁剪填满 320x240(保持比例,居中裁切)
            tw, th = 320, 240
            sw_, sh = im.size
            scale = max(tw / sw_, th / sh)
            im = im.resize((int(sw_ * scale + 0.5), int(sh * scale + 0.5)))
            nw, nh = im.size
            im = im.crop(((nw - tw) // 2, (nh - th) // 2, (nw - tw) // 2 + tw, (nh - th) // 2 + th))
            px = im.load()
            out = bytearray(tw * th * 2)
            i = 0
            for y in range(th):
                for x in range(tw):
                    r, g, b = px[x, y]
                    v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                    sv = ((v & 0xFF) << 8) | (v >> 8)        # 字节交换匹配面板
                    out[i] = sv & 0xFF; out[i + 1] = (sv >> 8) & 0xFF; i += 2
            with open(os.path.join(d, "clockbg.bin"), "wb") as f:
                f.write(out)
            self._bg_status()
            messagebox.showinfo("成功", "背景图已写入 SD(clockbg.bin)\nSD 插回开发板, 按 RST, 单击 KEY1 看时钟页。")
        except Exception as e:
            messagebox.showerror("失败", str(e))

    def _clear_bg(self):
        d = self._sd_dir()
        if not d:
            return
        fp = os.path.join(d, "clockbg.bin")
        try:
            if os.path.exists(fp):
                os.remove(fp)
            self._bg_status()
        except Exception as e:
            messagebox.showerror("失败", str(e))

    # ---- 控件 ----
    def _row(self, parent, label):
        fr = ttk.Frame(parent); fr.pack(fill="x", padx=8, pady=2)
        ttk.Label(fr, text=label, width=18).pack(side="left")
        return fr

    def _entry(self, parent, label, key):
        fr = self._row(parent, label)
        v = tk.StringVar(); self.vars[key] = v
        ttk.Entry(fr, textvariable=v).pack(side="left", fill="x", expand=True)

    def _combo(self, parent, label, key, values, note=None):
        fr = self._row(parent, label)
        v = tk.StringVar(); self.vars[key] = v
        cb = ttk.Combobox(fr, textvariable=v, values=values)
        cb.pack(side="left", fill="x", expand=True)
        if note:
            ttk.Label(parent, text=note, foreground="#888", font=("", 8),
                      wraplength=560, justify="left").pack(anchor="w", padx=28)
        return cb

    def _auto_resource(self):
        s = self.vars["speaker"].get().strip()
        sid = s.split()[-1] if s else ""
        if "uranus" in sid or sid.startswith("saturn"):
            self.vars["tts_resource"].set("seed-tts-2.0")        # 2.0 音色/角色
        elif "moon" in sid:
            self.vars["tts_resource"].set("volc.service_type.10029")  # 1.0 音色(实测可用)

    def _text(self, parent, label, key):
        fr = ttk.Frame(parent); fr.pack(fill="x", padx=8, pady=2)
        ttk.Label(fr, text=label, width=18).pack(side="left", anchor="n")
        t = tk.Text(fr, height=3, wrap="word"); t.pack(side="left", fill="x", expand=True)
        self.vars[key] = t

    def _scale(self, parent, label, key, lo, hi):
        fr = self._row(parent, label)
        v = tk.IntVar(); self.vars[key] = v
        val = ttk.Label(fr, width=6)
        ttk.Scale(fr, from_=lo, to=hi, variable=v,
                  command=lambda e, vv=v, l=val: l.config(text=str(int(vv.get())))).pack(side="left", fill="x", expand=True)
        val.pack(side="left")

    def _check(self, parent, label, key):
        v = tk.BooleanVar(); self.vars[key] = v
        ttk.Checkbutton(parent, text=label, variable=v).pack(anchor="w", padx=10, pady=2)

    def _color(self, parent, label, key):
        fr = self._row(parent, label)
        v = tk.StringVar(); self.vars[key] = v
        sw = tk.Label(fr, width=4, relief="solid", bd=1); sw.pack(side="left", padx=4)
        self._swatch = getattr(self, "_swatch", {}); self._swatch[key] = sw
        ttk.Label(fr, textvariable=v, width=8).pack(side="left")
        def pick():
            r, g, b = rgb565_to_rgb888(v.get() or "07FF")
            c = colorchooser.askcolor(initialcolor=(r, g, b))
            if c and c[0]:
                v.set(rgb888_to_rgb565_hex(int(c[0][0]), int(c[0][1]), int(c[0][2])))
                self._upd_swatch(key)
        ttk.Button(fr, text="选颜色", command=pick).pack(side="left", padx=4)

    def _upd_swatch(self, key):
        r, g, b = rgb565_to_rgb888(self.vars[key].get() or "07FF")
        self._swatch[key].config(bg="#%02x%02x%02x" % (r, g, b))

    # ---- 文件 ----
    def autofind(self, silent=False):
        for L in string.ascii_uppercase:
            p = "%s:\\deskpet.json" % L
            if os.path.exists(p):
                self.load(p); return
        if not silent:
            messagebox.showinfo("提示", "没在任何盘符根目录找到 deskpet.json，请用“打开…”选择。")

    def open_file(self):
        p = filedialog.askopenfilename(filetypes=[("deskpet.json", "deskpet.json"), ("JSON", "*.json")])
        if p: self.load(p)

    def load(self, path):
        try:
            with open(path, encoding="utf-8") as f:
                self.data = json.load(f)
        except Exception:
            self.data = dict(DEFAULTS)
        for k, dv in DEFAULTS.items():
            self.data.setdefault(k, dv)
        self.path = path
        self.path_lbl.config(text=path, foreground="#070")
        self._to_ui()
        self._bg_status()

    def _to_ui(self):
        for k, w in self.vars.items():
            val = self.data.get(k, DEFAULTS.get(k))
            if k in DISPLAY_MAP:
                w.set(DISPLAY_MAP[k].get(str(val), str(val)))  # 值 -> "中文 · 值"
                continue
            if isinstance(w, tk.Text):
                w.delete("1.0", "end"); w.insert("1.0", str(val))
            elif isinstance(w, tk.BooleanVar):
                w.set(bool(val))
            elif isinstance(w, tk.IntVar):
                w.set(int(val))
            else:
                w.set(str(val))
        if "eye_color" in getattr(self, "_swatch", {}):
            self._upd_swatch("eye_color")

    def _from_ui(self):
        for k, w in self.vars.items():
            if k in DISPLAY_MAP:
                s = w.get().strip()
                self.data[k] = s.split()[-1] if s else ""  # 取末尾 值
                continue
            if isinstance(w, tk.Text):
                self.data[k] = w.get("1.0", "end").strip()
            elif isinstance(w, tk.BooleanVar):
                self.data[k] = bool(w.get())
            elif isinstance(w, tk.IntVar):
                self.data[k] = int(w.get())
            else:
                self.data[k] = w.get().strip()

    def save(self):
        if not self.path:
            return self.save_as()
        self._write(self.path)

    def save_as(self):
        p = filedialog.asksaveasfilename(defaultextension=".json", initialfile="deskpet.json")
        if p: self.path = p; self.path_lbl.config(text=p, foreground="#070"); self._write(p)

    def _write(self, path):
        self._from_ui()
        try:
            with open(path, "w", encoding="utf-8") as f:
                json.dump(self.data, f, ensure_ascii=False, indent=2)
            messagebox.showinfo("成功", "已保存到\n%s\n\nSD 卡插回开发板，按 RST 复位即生效。" % path)
        except Exception as e:
            messagebox.showerror("失败", str(e))


if __name__ == "__main__":
    r = tk.Tk()
    App(r)
    r.mainloop()
