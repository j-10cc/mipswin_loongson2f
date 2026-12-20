#!/usr/bin/env python3
"""
Generate compact, freestanding C Smart Pinyin dictionary header
(ylime_dict_generated.h) for NT 4.0 MIPS YLIME.EXE.

Covers:
  1. All 3,755 GB2312-80 Level-1 Simplified Chinese characters via the exact
     GB2312-80 Pinyin-ordered syllable boundary table (396 Mandarin syllables),
     with high-frequency everyday characters promoted to the front of each
     syllable's candidate list.
  2. Curated high-frequency multi-character phrases (with automatic full-pinyin
     and initial-letter Jianpin matching at runtime in YLIME.EXE).
"""

import ctypes
import unicodedata
from pathlib import Path

def _build_cf_pinyin_fn():
    cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
    cf.CFStringCreateMutable.restype = ctypes.c_void_p
    cf.CFStringCreateMutable.argtypes = [ctypes.c_void_p, ctypes.c_long]
    cf.CFStringCreateWithCString.restype = ctypes.c_void_p
    cf.CFStringCreateWithCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]
    cf.CFStringAppend.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    cf.CFStringTransform.restype = ctypes.c_bool
    cf.CFStringTransform.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_bool]
    cf.CFStringGetCString.restype = ctypes.c_bool
    cf.CFStringGetCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long, ctypes.c_uint32]
    cf.CFRelease.argtypes = [ctypes.c_void_p]
    t_han = cf.CFStringCreateWithCString(None, b"Han-Latin", 0x08000100)
    buf = ctypes.create_string_buffer(64)

    def to_py(ch: str) -> str:
        ms = cf.CFStringCreateMutable(None, 0)
        s = cf.CFStringCreateWithCString(None, ch.encode("utf-8"), 0x08000100)
        cf.CFStringAppend(ms, s)
        cf.CFStringTransform(ms, None, t_han, False)
        cf.CFStringGetCString(ms, buf, 64, 0x08000100)
        cf.CFRelease(s)
        cf.CFRelease(ms)
        raw = buf.value.decode("utf-8").strip().lower()
        # Preserve ü -> v for l/n syllables before stripping tone marks
        raw = raw.replace("ǖ", "v").replace("ǘ", "v").replace("ǚ", "v").replace("ǜ", "v").replace("ü", "v")
        nfd = unicodedata.normalize("NFD", raw)
        asc = "".join(c for c in nfd if "a" <= c <= "z")
        return asc

    return to_py

def build_syllable_map():
    to_py = _build_cf_pinyin_fn()
    syl_chars = {}
    # All 6,763 GB2312-80 characters (Level 1 0xB0A1..0xD7F9 + Level 2 0xD8A1..0xF7FE)
    for b1 in range(0xB0, 0xF8):
        b2_end = 0xFA if b1 == 0xD7 else 0xFF
        for b2 in range(0xA1, b2_end):
            ch = bytes([b1, b2]).decode("gb2312")
            py = to_py(ch)
            if not py:
                continue
            # Also normalize j/q/x/y + v -> u (standard Pinyin input convention)
            if py.startswith(("jv", "qv", "xv", "yv")):
                py = py[0] + "u" + py[2:]
            syl_chars.setdefault(py, []).append(ch)

    # Apply frequency boost: put FREQ_BOOST characters first (preserving uniqueness)
    final_map = {}
    for py, chars in sorted(syl_chars.items()):
        boost = list(FREQ_BOOST.get(py, ""))
        seen = set()
        ordered = []
        for c in boost + chars:
            if c not in seen:
                seen.add(c)
                ordered.append(c)
        final_map[py] = ordered
    return final_map

# High-frequency everyday characters promoted to the front of each syllable
FREQ_BOOST = {
    "a": "啊阿", "ai": "爱哀", "an": "安按案", "ba": "把吧八爸", "bai": "白百败",
    "ban": "办半版班", "bang": "帮榜", "bao": "报保包宝", "bei": "北被备倍",
    "ben": "本奔", "bi": "比必笔闭", "bian": "变边编便", "biao": "表标",
    "bie": "别", "bing": "并病冰", "bo": "播波博", "bu": "不部布步补",
    "cai": "才采菜财", "can": "参餐", "cao": "草操", "ce": "测策册",
    "cha": "查差茶插", "chan": "产", "chang": "长常场厂", "chao": "超朝",
    "che": "车撤", "chen": "陈称沉", "cheng": "成程城称乘", "chi": "吃持池尺",
    "chong": "重充冲", "chu": "出初处除触", "chuan": "传穿船串", "chuang": "窗创床",
    "chun": "春纯", "ci": "次此词辞", "cong": "从聪", "cu": "粗促", "cun": "存村寸",
    "cuo": "错措", "da": "大打达答", "dai": "代带待戴", "dan": "但单弹淡",
    "dang": "当党档挡", "dao": "到道导倒刀", "de": "的得德", "deng": "等登灯",
    "di": "地的第低底", "dian": "点电店典", "diao": "调掉", "ding": "定顶订",
    "dong": "东动懂冬", "dou": "都斗豆", "du": "度读独都毒", "duan": "段短断端",
    "dui": "对队堆", "duo": "多度夺朵", "e": "额俄恶", "er": "而二儿耳",
    "fa": "发法罚", "fan": "反饭翻范繁", "fang": "方放房防访", "fei": "非飞费肥",
    "fen": "分份粉纷", "feng": "风封丰峰", "fu": "服复副付父富",
    "gai": "改该概盖", "gan": "感干敢赶", "gang": "刚钢港", "gao": "高告稿",
    "ge": "个各格歌哥", "gei": "给", "gen": "跟根", "geng": "更",
    "gong": "工公共功供", "gou": "够构购狗", "gu": "故古固股鼓", "gua": "挂瓜",
    "guan": "关管观官馆", "guang": "光广", "gui": "规贵归轨", "guo": "国过果锅",
    "hai": "还海害孩", "han": "汉含寒喊", "hang": "行航", "hao": "好号毫耗",
    "he": "和合河何核", "hei": "黑", "hen": "很恨狠", "heng": "横衡",
    "hong": "红宏洪", "hou": "后候厚猴", "hu": "户互护呼湖", "hua": "化话花画华",
    "huai": "坏怀", "huan": "换还欢环缓", "huang": "黄皇慌", "hui": "会回汇灰绘",
    "hun": "混婚", "huo": "或活火获货",
    "ji": "机及几己记计级极基集", "jia": "家加价假架", "jian": "件见间建简健减",
    "jiang": "将讲江降奖", "jiao": "教交叫较角校", "jie": "接解节界结借姐",
    "jin": "进今近金仅紧尽", "jing": "经精京静景警竟", "jiu": "就九久旧救酒",
    "ju": "具局据句居举距", "juan": "卷捐", "jue": "决觉绝角", "jun": "军均君",
    "ka": "卡", "kai": "开凯", "kan": "看刊", "kang": "康抗", "kao": "考靠烤",
    "ke": "可科客刻课克", "ken": "肯", "kong": "空控恐", "kou": "口扣",
    "ku": "库苦酷哭", "kuai": "快块", "kuan": "宽款", "kuang": "框况矿",
    "kun": "困", "kuo": "扩括",
    "la": "拉啦落", "lai": "来赖", "lan": "蓝栏兰懒", "lang": "浪朗", "lao": "老劳",
    "le": "了乐", "lei": "类累雷", "leng": "冷", "li": "里理力立利离例历",
    "lian": "连联练脸链", "liang": "两量亮良凉", "liao": "了料聊疗", "lie": "列烈",
    "lin": "林临邻", "ling": "领另零令灵", "liu": "流留六刘", "long": "龙隆",
    "lou": "楼漏", "lu": "路录陆露炉", "lv": "率绿旅律滤", "luan": "乱",
    "lun": "论轮", "luo": "落罗逻",
    "ma": "吗妈马码", "mai": "买卖麦迈", "man": "满慢漫", "mang": "忙盲",
    "mao": "毛贸帽猫", "me": "么", "mei": "没每美妹梅煤", "men": "们门",
    "meng": "梦蒙盟", "mi": "密米迷秘", "mian": "面免棉眠", "miao": "秒描苗妙",
    "min": "民敏", "ming": "明名命鸣", "mo": "模末默磨膜", "mou": "某谋",
    "mu": "目木母幕",
    "na": "那拿哪纳", "nai": "耐乃奶", "nan": "难南男", "nao": "脑闹",
    "ne": "呢", "nei": "内", "neng": "能", "ni": "你拟泥逆", "nian": "年念粘",
    "niang": "娘", "niao": "鸟", "nin": "您", "ning": "宁凝", "niu": "牛纽",
    "nong": "农弄浓", "nu": "努怒", "nv": "女", "nuan": "暖",
    "ou": "欧偶", "pa": "怕爬", "pai": "排派拍牌", "pan": "盘判盼",
    "pang": "旁胖", "pao": "跑泡抛", "pei": "配培陪赔", "pen": "喷盆",
    "peng": "朋碰棚", "pi": "批皮匹啤", "pian": "片篇偏骗", "piao": "票漂",
    "pin": "品频拼贫", "ping": "平评屏瓶凭", "po": "破迫坡", "pu": "普铺扑",
    "qi": "起其期气七企器奇齐", "qia": "恰卡", "qian": "前千签钱浅欠",
    "qiang": "强抢墙枪", "qiao": "桥巧敲悄", "qie": "切且", "qin": "亲勤琴",
    "qing": "请清情轻青庆", "qiong": "穷", "qiu": "求球秋", "qu": "去区取曲趣",
    "quan": "全权圈劝泉", "que": "确却缺", "qun": "群",
    "ran": "然染燃", "rang": "让", "rao": "绕扰", "re": "热惹", "ren": "人认任忍",
    "reng": "仍扔", "ri": "日", "rong": "容融荣", "rou": "肉柔", "ru": "如入乳",
    "ruan": "软", "rui": "锐瑞", "run": "润", "ruo": "若弱",
    "sa": "撒萨", "sai": "赛", "san": "三散伞", "sao": "扫", "se": "色",
    "sen": "森", "sha": "杀沙啥", "shan": "山删善闪", "shang": "上商伤尚赏",
    "shao": "少烧绍稍", "she": "设社涉射舍", "shen": "身深什神审申",
    "sheng": "生声省升胜剩", "shi": "是时事使实市十世师式示始试适室",
    "shou": "手收受首售守", "shu": "数书树属术输熟鼠", "shua": "刷",
    "shuai": "率帅衰", "shuang": "双爽", "shui": "水谁税睡", "shun": "顺瞬",
    "shuo": "说硕", "si": "四思司死私丝似", "song": "送松宋", "sou": "搜",
    "su": "速素诉苏宿", "suan": "算酸", "sui": "随岁虽碎", "sun": "损孙",
    "suo": "所锁缩索",
    "ta": "他她它塔踏", "tai": "台太态抬", "tan": "谈探弹碳叹", "tang": "糖堂躺",
    "tao": "套讨逃陶", "te": "特", "teng": "腾疼", "ti": "体提题替梯",
    "tian": "天田添甜填", "tiao": "条调跳挑", "tie": "铁贴", "ting": "听停厅庭挺",
    "tong": "同通统痛铜童", "tou": "头投透偷", "tu": "图土突途涂", "tuan": "团",
    "tui": "推退腿", "tuo": "脱拖托拓",
    "wa": "挖瓦娃", "wai": "外", "wan": "完万晚玩弯碗", "wang": "网王望往忘",
    "wei": "为位未维委微围味威", "wen": "文问温稳闻", "wo": "我握卧",
    "wu": "无五物务误舞武午屋",
    "xi": "系西息希习细洗喜吸戏", "xia": "下夏吓狭", "xian": "现先线限显县险鲜",
    "xiang": "想向项像相响详享香", "xiao": "小效校消笑销晓", "xie": "些写谢协鞋斜",
    "xin": "新心信芯辛欣", "xing": "行性形星兴醒姓幸", "xiong": "兄胸雄熊",
    "xiu": "修休秀袖", "xu": "需许续序须虚", "xuan": "选宣旋悬", "xue": "学雪血",
    "xun": "讯寻训迅巡循",
    "ya": "压亚牙雅呀", "yan": "研严言验演眼沿烟颜", "yang": "样养阳洋央扬",
    "yao": "要药摇邀遥咬", "ye": "也业页夜野爷叶", "yi": "一以已意义异易亿医移依仪",
    "yin": "因音引印银隐饮", "ying": "应影营英硬迎赢", "yong": "用永拥勇泳",
    "you": "有又由友优油游右邮", "yu": "于与语预遇域育雨余玉", "yuan": "元原员院远源圆愿",
    "yue": "月约越阅乐", "yun": "运云允许韵",
    "za": "杂砸", "zai": "在再载灾仔", "zan": "赞暂咱", "zang": "藏脏葬",
    "zao": "早造遭噪", "ze": "则责择泽", "zen": "怎", "zeng": "增曾赠",
    "zha": "查炸扎", "zhai": "摘窄债", "zhan": "展战站占粘", "zhang": "张长章账掌涨",
    "zhao": "找照招召着", "zhe": "这着者折哲", "zhen": "真针阵镇振震",
    "zheng": "正政证整争征症", "zhi": "之只知制直指治至志质置支值织",
    "zhong": "中重种众终钟忠", "zhou": "周州洲轴", "zhu": "主注住助著逐祝猪",
    "zhua": "抓", "zhuan": "转专传赚", "zhuang": "装状撞庄", "zhui": "追坠",
    "zhun": "准", "zhuo": "桌着捉", "zi": "自子字资紫仔", "zong": "总宗综纵",
    "zou": "走奏", "zu": "组足族祖阻租", "zuan": "钻", "zui": "最罪嘴醉",
    "zun": "尊遵", "zuo": "做作坐座左昨",
}

# Everyday & Windows/Office/Loongson multi-character Smart Pinyin phrases
# Format: (full_pinyin, jianpin, utf8_phrase)
PHRASES = [
    ("nihao", "nh", "你好"), ("ninhao", "nh", "您好"), ("xiexie", "xx", "谢谢"),
    ("zaijian", "zj", "再见"), ("duibuqi", "dbq", "对不起"), ("meiguanxi", "mgx", "没关系"),
    ("zhongguo", "zg", "中国"), ("beijing", "bj", "北京"), ("shanghai", "sh", "上海"),
    ("guangzhou", "gz", "广州"), ("shenzhen", "sz", "深圳"), ("chengdu", "cd", "成都"),
    ("hangzhou", "hz", "杭州"), ("nanjing", "nj", "南京"), ("wuhan", "wh", "武汉"),
    ("longxin", "lx", "龙芯"), ("yilong", "yl", "逸珑"), ("zhongwen", "zw", "中文"),
    ("yingwen", "yw", "英文"), ("jianti", "jt", "简体"), ("fanti", "ft", "繁体"),
    ("pinyin", "py", "拼音"), ("shurufa", "srf", "输入法"), ("zhineng", "zn", "智能"),
    ("zhinengpinyin", "znpy", "智能拼音"), ("xitong", "xt", "系统"), ("shezhi", "sz", "设置"),
    ("diannao", "dn", "电脑"), ("jisuanji", "jsj", "计算机"), ("ruanjian", "rj", "软件"),
    ("yingjian", "yj", "硬件"), ("qudong", "qd", "驱动"), ("chengxu", "cx", "程序"),
    ("wenjian", "wj", "文件"), ("wenjianjia", "wjj", "文件夹"), ("wendang", "wd", "文档"),
    ("biaoge", "bg", "表格"), ("huandengpian", "hdp", "幻灯片"), ("jishiben", "jsb", "记事本"),
    ("youjian", "yj", "邮件"), ("shoujianxiang", "sjx", "收件箱"), ("fajianxiang", "fjx", "发件箱"),
    ("caogaoxiang", "cgx", "草稿箱"), ("lianxiren", "lxr", "联系人"), ("rili", "rl", "日历"),
    ("renwu", "rw", "任务"), ("riji", "rj", "日记"), ("bianqian", "bq", "便签"),
    ("dakai", "dk", "打开"), ("baocun", "bc", "保存"), ("lingcunwei", "lcw", "另存为"),
    ("guanbi", "gb", "关闭"), ("tuichu", "tc", "退出"), ("dayin", "dy", "打印"),
    ("yulan", "yl", "预览"), ("xinjian", "xj", "新建"), ("shanchu", "sc", "删除"),
    ("fuzhi", "fz", "复制"), ("zhantie", "zt", "粘贴"), ("jianqie", "jq", "剪切"),
    ("chexiao", "cx", "撤销"), ("chongzuo", "cz", "重做"), ("chazhao", "cz", "查找"),
    ("tihuan", "th", "替换"), ("quanxuan", "qx", "全选"), ("bianji", "bj", "编辑"),
    ("chakan", "ck", "查看"), ("charu", "cr", "插入"), ("geshi", "gs", "格式"),
    ("gongju", "gj", "工具"), ("chuangkou", "ck", "窗口"), ("bangzhu", "bz", "帮助"),
    ("guanyu", "gy", "关于"), ("queding", "qd", "确定"), ("quxiao", "qx", "取消"),
    ("yingyong", "yy", "应用"), ("shuxing", "sx", "属性"), ("xuanxiang", "xx", "选项"),
    ("kongzhimianban", "kzmb", "控制面板"), ("wangluo", "wl", "网络"), ("wuxian", "wx", "无线"),
    ("lianjie", "lj", "连接"), ("duankai", "dk", "断开"), ("shuaxin", "sx", "刷新"),
    ("chongqi", "cq", "重启"), ("guanji", "gj", "关机"), ("zhuxiao", "zx", "注销"),
    ("anzhuang", "az", "安装"), ("xiezai", "xz", "卸载"), ("shengji", "sj", "升级"),
    ("ceshi", "cs", "测试"), ("chenggong", "cg", "成功"), ("shibai", "sb", "失败"),
    ("cuowu", "cw", "错误"), ("jinggao", "jg", "警告"), ("tishi", "ts", "提示"),
    ("wancheng", "wc", "完成"), ("kaishi", "ks", "开始"), ("jieshu", "js", "结束"),
    ("jixu", "jx", "继续"), ("zanting", "zt", "暂停"), ("tingzhi", "tz", "停止"),
    ("xiayibu", "xyb", "下一步"), ("shangyibu", "syb", "上一步"), ("fanhui", "fh", "返回"),
    ("women", "wm", "我们"), ("nimen", "nm", "你们"), ("tamen", "tm", "他们"),
    ("zheli", "zl", "这里"), ("nali", "nl", "那里"), ("shenme", "sm", "什么"),
    ("zenme", "zm", "怎么"), ("weishenme", "wsm", "为什么"), ("keyi", "ky", "可以"),
    ("meiyou", "my", "没有"), ("yinwei", "yw", "因为"), ("suoyi", "sy", "所以"),
    ("danshi", "ds", "但是"), ("ruguo", "rg", "如果"), ("yijing", "yj", "已经"),
    ("xianzai", "xz", "现在"), ("jintian", "jt", "今天"), ("mingtian", "mt", "明天"),
    ("zuotian", "zt", "昨天"), ("shijian", "sj", "时间"), ("riqi", "rq", "日期"),
    ("gongzuo", "gz", "工作"), ("xuexi", "xx", "学习"), ("shenghuo", "sh", "生活"),
    ("pengyou", "py", "朋友"), ("tongshi", "ts", "同事"), ("laoshi", "ls", "老师"),
    ("xuesheng", "xs", "学生"), ("gongsi", "gs", "公司"), ("bumen", "bm", "部门"),
    ("xiangmu", "xm", "项目"), ("jihua", "jh", "计划"), ("baogao", "bg", "报告"),
    ("zongjie", "zj", "总结"), ("huiyi", "hy", "会议"), ("tongzhi", "tz", "通知"),
    ("wenti", "wt", "问题"), ("fangfa", "ff", "方法"), ("fangan", "fa", "方案"),
    ("jiejue", "jj", "解决"), ("zhichi", "zc", "支持"), ("xianshi", "xs", "显示"),
    ("ziti", "zt", "字体"), ("songti", "st", "宋体"), ("heiti", "ht", "黑体"),
    ("kaiti", "kt", "楷体"), ("daxiao", "dx", "大小"), ("yanse", "ys", "颜色"),
    ("zuomian", "zm", "桌面"), ("renwulan", "rwl", "任务栏"), ("caidan", "cd", "菜单"),
    ("anniu", "an", "按钮"), ("duihuakuang", "dhk", "对话框"), ("liebiao", "lb", "列表"),
    ("biaoti", "bt", "标题"), ("neirong", "nr", "内容"), ("mima", "mm", "密码"),
    ("yonghu", "yh", "用户"), ("yonghuming", "yhm", "用户名"), ("zhanghao", "zh", "账号"),
    ("dizhi", "dz", "地址"), ("lujing", "lj", "路径"), ("cipan", "cp", "磁盘"),
    ("neicun", "nc", "内存"), ("yingpan", "yp", "硬盘"), ("upan", "up", "U盘"),
    ("jianpan", "jp", "键盘"), ("shubiao", "sb", "鼠标"), ("pingmu", "pm", "屏幕"),
    ("shengyin", "sy", "声音"), ("yinliang", "yl", "音量"), ("dianchi", "dc", "电池"),
    ("liangdu", "ld", "亮度"), ("shuju", "sj", "数据"), ("xinxi", "xx", "信息"),
    ("xiaoxi", "xx", "消息"), ("fuwu", "fw", "服务"), ("fuwuqi", "fwq", "服务器"),
    ("kehuduan", "khd", "客户端"), ("liulanqi", "llq", "浏览器"), ("wangye", "wy", "网页"),
    ("xiazai", "xz", "下载"), ("shangchuan", "sc", "上传"), ("fasong", "fs", "发送"),
    ("jieshou", "js", "接收"), ("huifu", "hf", "回复"), ("zhuanfa", "zf", "转发"),
    ("tianjia", "tj", "添加"), ("xiugai", "xg", "修改"), ("gengxin", "gx", "更新"),
    ("baohu", "bh", "保护"), ("anquan", "aq", "安全"), ("zhengchang", "zc", "正常"),
    ("yichang", "yc", "异常"), ("kuaisu", "ks", "快速"), ("wending", "wd", "稳定"),
    ("feichang", "fc", "非常"), ("feichanghao", "fch", "非常好"), ("henhao", "hh", "很好"),
    ("meiwenti", "mwt", "没问题"), ("qingdengdai", "qdd", "请等待"),
    ("huanying", "hy", "欢迎"), ("shiyong", "sy", "使用"),
]


def emit_header(out_path: Path):
    syl_map = build_syllable_map()

    # Build flat UTF-16 pool for single-char syllables
    char_pool = []
    syl_entries = []
    for py, chars in sorted(syl_map.items()):
        off = len(char_pool)
        for c in chars:
            char_pool.append(ord(c))
        syl_entries.append((py, off, len(chars)))

    # Build flat UTF-16 pool for phrases
    phrase_pool = []
    phrase_entries = []
    seen_p = set()
    for py, jp, text in sorted(PHRASES, key=lambda x: (x[0], x[2])):
        if (py, text) in seen_p:
            continue
        seen_p.add((py, text))
        off = len(phrase_pool)
        for c in text:
            phrase_pool.append(ord(c))
        phrase_entries.append((py, jp, off, len(text)))

    lines = [
        "/* Auto-generated by gen_pinyin_dict.py — DO NOT EDIT BY HAND */",
        "#ifndef YLIME_DICT_GENERATED_H",
        "#define YLIME_DICT_GENERATED_H",
        "",
        "typedef struct {",
        "    const char *py;",
        "    unsigned short off;",
        "    unsigned short count;",
        "} YlPySylEntry;",
        "",
        "typedef struct {",
        "    const char *py;",
        "    const char *jp;",
        "    unsigned short off;",
        "    unsigned short len;",
        "} YlPyPhraseEntry;",
        "",
        f"#define YLIME_SYL_COUNT {len(syl_entries)}u",
        f"#define YLIME_PHRASE_COUNT {len(phrase_entries)}u",
        "",
        f"static const unsigned short g_ylime_char_pool[{len(char_pool)}] = {{",
    ]
    for i in range(0, len(char_pool), 12):
        chunk = ", ".join(f"0x{v:04X}u" for v in char_pool[i:i+12])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("")
    lines.append(f"static const YlPySylEntry g_ylime_syls[{len(syl_entries)}] = {{")
    for py, off, cnt in syl_entries:
        lines.append(f'    {{ "{py}", {off}u, {cnt}u }},')
    lines.append("};")
    lines.append("")
    lines.append(f"static const unsigned short g_ylime_phrase_pool[{len(phrase_pool)}] = {{")
    for i in range(0, len(phrase_pool), 12):
        chunk = ", ".join(f"0x{v:04X}u" for v in phrase_pool[i:i+12])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("")
    lines.append(f"static const YlPyPhraseEntry g_ylime_phrases[{len(phrase_entries)}] = {{")
    for py, jp, off, ln in phrase_entries:
        lines.append(f'    {{ "{py}", "{jp}", {off}u, {ln}u }},')
    lines.append("};")
    lines.append("")
    lines.append("#endif /* YLIME_DICT_GENERATED_H */")
    lines.append("")

    out_path.write_text("\n".join(lines), encoding="utf-8")
    print(f"Generated {out_path}: {len(syl_entries)} syllables, {len(char_pool)} chars, {len(phrase_entries)} phrases")


if __name__ == "__main__":
    out = Path(__file__).resolve().parent / "ylime_dict_generated.h"
    emit_header(out)
