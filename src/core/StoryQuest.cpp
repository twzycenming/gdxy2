#include "core/StoryQuest.hpp"

#include "core/DatabaseInit.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/QuestStore.hpp"
#include "core/NpcAutoLink.hpp"
#include "core/SQLiteDB.h"
#include "core/TaskReward.hpp"
#include "core/TitleStore.hpp"
#include "core/RoleGrowth.hpp"
#include "utils.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

namespace
{
    const char* kGuide = "引导_升级检测";
    const char* kClaim = "领取称谓";

    const char* kQFly   = "称谓1_教训飞贼";
    const char* kQGhost = "称谓1_教训食婴鬼";
    const char* kQHand  = "称谓1_教训食婴鬼手下";
    const char* kQChild = "称谓1_失踪的小孩";

    // 二称
    const char* kQ2Soul  = "称谓2_定魂珠";
    const char* kQ2Water = "称谓2_水陆大会";
    const char* kQ2Sutra = "称谓2_般若多罗密心经";

    // 三称
    const char* kQ3Spring = "称谓3_春三十娘";
    const char* kQ3Bandit = "称谓3_山贼之灵";
    const char* kQ3Pearl  = "称谓3_夜光珠";
    const char* kQ3Dew    = "称谓3_羊脂仙露";

    // 四称
    const char* kQ4Army   = "称谓4_加入天兵";
    const char* kQ4Shard  = "称谓4_四琉璃碎片";
    const char* kQ4Soul   = "称谓4_摄魂鬼";
    const char* kQ4Pig    = "称谓4_滋扰高小姐的妖怪";

    // 五称
    const char* kQ5Dish  = "称谓5_天宫名菜";
    const char* kQ5Wine  = "称谓5_天宫玉酒";
    const char* kQ5Zixia = "称谓5_找到紫霞";

    // 六称
    const char* kQ6Fate   = "称谓6_孽缘";
    const char* kQ6Laozun = "称谓6_孽缘之太上老君";
    const char* kQ6Love   = "称谓6_孽缘之思情";
    const char* kQ6Corpse = "称谓6_孽缘之海底妖尸";

    // 七称
    const char* kQ7Whip = "称谓7_玄天神鞭";
    const char* kQ7Tang = "称谓7_拯救唐僧";

    // 八称
    const char* kQ8Sutra = "称谓8_妙法莲华经";
    const char* kQ8Past  = "称谓8_一万三千年之前";

    // 九称
    const char* kQ9Tiger  = "称谓9_斧头帮的白虎";
    const char* kQ9Wukong = "称谓9_抹杀孙悟空";
    const char* kQ9Mountain = "称谓9_蟠桃园的山妖";

    // 十称
    const char* kQ10Nine = "称谓10_九生九死";

    // 十一称
    const char* kQ11Treasure = "称谓11_佛家宝物";
    const char* kQ11Bell     = "称谓11_紫霞的金铃";
    const char* kQ11Samurai  = "称谓11_夕阳武士";

    // 十二称
    const char* kQ12DuWang   = "称谓12_度亡经";
    const char* kQ12Xuanzang = "称谓12_玄奘身世";
    const char* kQ12Four     = "称谓12_四圣戏禅心";

    // 十三称
    const char* kQ13Road  = "称谓13_取经路上";
    const char* kQ13Ginseng = "称谓13_偷吃人参果";

    // 十四称
    const char* kQ14Bone = "称谓14_三打白骨精";

    // 坐骑一
    const char* kQ15Mount1 = "坐骑1_信字当头";
    const char* kQ15Spirit = "灵兽降世";
    const char* kQ15Mount2 = "坐骑2_惩恶扬善";
    const char* kQ15Mount3 = "坐骑3_义薄云天";
    const char* kQ15Mount4 = "坐骑4_锲而不舍";
    // 坐骑五
    const char* kQ15Mount5 = "坐骑5_才智双全";
    const char* M5QGold  = "坐骑5_金铭神珠";
    const char* M5QWood  = "坐骑5_巨木神珠";
    const char* M5QSea   = "坐骑5_沧海神珠";
    const char* M5QFire  = "坐骑5_烈焰神珠";
    const char* M5QChaos = "坐骑5_混沌神珠";
    // 坐骑六
    const char* kQ15Mount6 = "坐骑6_勇往直前";

    // ------------------------------------------------------------------------
    //  称谓剧情的「任务取详情」数据（lua task\称谓剧情\*.lua 的 local _详情）
    //    口径：任务:任务取详情 → _详情[self.进度 + 1]
    //    由 tools\inc加密\lua数据转inc\gen_story_quest_detail.py 生成，勿手改
    // ------------------------------------------------------------------------
#include "StoryQuestDetailData.inc"


    long long Rid(RoleInfo& r) { return r.DBNum("id"); }

    // 坐骑四「锲而不舍」台词表（lua task\坐骑剧情\坐骑4_锲而不舍.lua 的 _台词[1..40]，原文照抄）
    //   下标 = 已显示的台词数（0 基），即 Talk() 的语义
    static const char* kM4[40] = {
        /* 1 */ "我和无名小妖交手后发现一个疑问，就凭借他的能力，根本不可能潜入灵兽村摄走小白虎的魂魄，其中必然有幕后主使，您认为呢？",
        /* 2 */ "不错，不错……我问过小崽崽之后也觉得很是奇怪，可究竟是谁要对一个小孩子下如此毒手呢？目的又是什么呢？",
        /* 3 */ "我想把无名小妖抓来询问一翻，长老你看如何？",
        /* 4 */ "啊，怎么又是你！！",
        /* 5 */ "认得我就好，到底是谁潜入灵兽村将小白虎的魂魄摄去，又是谁指示你看守魂魄的？？快快如实招来，还可留下你这条烂命，嘿嘿！！",
        /* 6 */ "得饶人处且饶人，不要逼人太甚。",
        /* 7 */ "想不到你嘴巴还蛮硬，我只抓你回去，慢慢审问。",
        /* 8 */ "无名小妖我已经抓来了，可他死活都不说！",
        /* 9 */ "能拿到人就好办了。你把他交给朱雀长老那鬼丫头，一准能问出来！",
        /*10 */ "我已经帮你问出无名小妖的幕后指使者了。",
        /*11 */ "是谁躲起来不干好事？？莫非……",
        /*12 */ "他就是化身成人形躲在洛阳城内的黑风老妖。",
        /*13 */ "我这就去除掉他。",
        /*14 */ "你一路小心，不要心急，有什么困难就回来找我。",
        /*15 */ "该死的黑风老妖，仗着些许变身术，又在此害人！此番被我法眼识破，休想逃得性命！",
        /*16 */ "没空和你纠缠，小娃娃，看老夫的飞天之法，先走一步了，哈哈。",
        /*17 */ "唉，好不容易遇到黑风老妖，又被他用飞天之法跑掉了。",
        /*18 */ "听说太上老君有一法宝名为天罗能破此法。",
        /*19 */ "我这就去找太上老君将此法宝借来一用。",
        /*20 */ "黑风老妖？？天庭早想除灭此妖了，但此妖孽善于隐藏和逃跑，一直每人愿意前往，既然你有心除去此妖，那就交给你办了。",
        /*21 */ "（如此歪打正着？？既然他有求于我，看来借天罗一事应该不成问题！）我就是因为他擅长用飞天之法逃跑，才想找你借“天罗”一用。",
        /*22 */ "不过……此时法宝我在我身上…你要想要帮我去找狐狸贝贝拿回来，用完后再还给我。",
        /*23 */ "（就知道没那么便宜的事）好你个白胡子老头，居然敢将仙家宝物私自借给妖魔，看我不上玉帝面前奏你一本。",
        /*24 */ "哈哈，休得陷害老儿，确实是那狐狸精趁我疏忽，偷偷拿走的。",
        /*25 */ "哎，说来惭愧，老儿一向心慈手软，偏偏这狐狸又一副楚楚可怜的模样，实在狠不下心来追回。",
        /*26 */ "呜呜，一点都不知道怜香惜玉，破天罗拿去便是，谁有稀罕那老头子。",
        /*27 */ "该死的黑风老妖，仗着些许变身术，又在此害人！此番又被我法眼识破，休想再次逃得性命！",
        /*28 */ "没空和你纠缠，小娃娃，看老夫的遁地之术，先走一步了，哈哈。",
        /*29 */ "哎，好不容易再次遇到黑风老妖，没提防他用遁地之术还是跑掉了。",
        /*30 */ "没想到黑风老妖居然修炼成了遁地之术这等妖术，看来要想除它，非玄奘大师的地网不行。",
        /*31 */ "我这就去找玄奘大师将此法宝借来一用。",
        /*32 */ "阿弥陀佛，贫僧劝过黑风老妖好多次，要他改恶行善，可他就是不听。",
        /*33 */ "嘿嘿，既然知道，那就请高僧赐地网一用，让在下去收了那妖精。",
        /*34 */ "人命是命，妖命也是命。为救一命伤一命，有何功德？？我们要以一颗慈悲的心去感化它，让它认识到自己的错误，感受到行善的美好，自觉的走上正途。",
        /*35 */ "（叽叽歪歪，你烦也是不烦！）谈什么振国，讲什么功德？？？我就知杀人偿命，我就知黑风老妖一日不除，数不清的无辜就会遭到祸害！！！为了少一点人收到伤害，我情愿开杀戒，情愿接受我佛的处罚。",
        /*36 */ "要“入世修”，需有大毅力，待通过贫僧的考验再去也不迟。",
        /*37 */ "既然你有如此鉴定的毅力，这地网就姑且借你一用。",
        /*38 */ "这下看你怎么跑！！！",
        /*39 */ "恭喜朱雀姐姐，黑风老妖终于被彻底消灭，再也不能为祸人间了。",
        /*40 */ "呵呵，这真乃喜事一件。你又立下如此大功，值得庆贺，值得嘉奖！！姐姐没什么好东西，这颗灵气蛋你收下，就算姐姐给你的一点小小奖励。",
    };
    // 坐骑四：被黑风老妖附身的洛阳五人（固定 NPC，lua 用 黑山老妖[名称] 标记是否已打过）
    bool IsMount4LuoYang(const std::string& n)
    {
        return n == "胡大力" || n == "何小姐" || n == "满堂春" ||
               n == "小香玉" || n == "雷小二";
    }

    // ==================== 坐骑五「才智双全」 ====================
    // lua 原文台词 1~33（_台词 表），0 表示玩家原形头像
    const char* kM5[33] = {
        /*1 */ "玄武长老，我发现……灵兽村好像……",
        /*2 */ "看来你已经知道不少事情了，也没有什么需要继续隐瞒你的，今天就把真相全告诉于你。一万三千年前的战争相比已经知道，本来以为世界可以就此清净太平，可没想到锁妖碑居然出现了裂痕。",
        /*3 */ "虽然经过全体灵兽村民的努力，裂痕被暂时修复了。但一些修罗族的小喽喽缺趁这个机会逃了出来，而从碑中扩散出来的唳气也影响到了众多修为较低的幼兽，导致他们叛逃出灵兽村，成为人们口中的妖怪，真是我辈耻辱，痛心呀！上次你铲除的黑风老妖其实就是修罗族在外头结识的帮凶。而黑风老妖之所以摄走小崽崽的魂魄就是想借此要挟灵兽村。",
        /*4 */ "（传说中性情执拗，刚烈，勇猛好战，以参保著称的修罗族？？我可不能袖手旁观）修罗族的残忍世间早有传闻，逃脱出来的喽啰们在哪里？我可不能坐视他们祸害人间，这就去铲除他们。",
        /*5 */ "但请稍安勿躁，你的本领固然超群，战胜喽啰们当然不成问题。可是他们之中有一位叫“梦魔”的能力超群，隐隐成了他们的首领。就你现在的实力而言，要和“梦魔”抗衡还略显不足啊。",
        /*6 */ "那怎么办呢…",
        /*7 */ "你也不要着急，我族上古大能留下了一个上古瑰宝，需进入五行阵中通过考验后方能获取。打开阵法需要找齐金铭神珠，巨木神珠，沧海神珠，烈焰神珠和混沌神珠。",
        /*8 */ "我身边的这五位兄弟就是看守五行阵之人，你通过他们的考验后就能进入阵内取得上古魄宝。",
        /*9 */ "什么考验？不是找到五行神珠就可以……？",
        /*10*/ "你找到了五行神珠仅仅是或许可以开启五行阵，但你找不到五行神珠却是一定不可以开启五行阵，你不要以为有了五行珍珠就一定可以开启五行阵，也不要以为…",
        /*11*/ "我明白了，我明白了，请您那是告诉我应该怎么做吧。（我怎么发现麒麟村长越来越像一个人了呢，他到底是跟谁学的这么啰嗦？）",
        /*12*/ "他们五个人分别将五行神珠放入阵眼就能将阵打开。",
        /*13*/ "那我给他们不就得了！",
        /*14*/ "别给……等等，关键问题在于。时日过了那么久，他们已经不记得自己的职责是放哪一颗五行神珠了。",
        /*15*/ "什么！忘记了……那……",
        /*16*/ "不过他们每人都音乐记得二颗神珠的位置，其实关于一颗神珠的记忆是对，另外一颗的记忆是错的。你可以和他们聊聊，看看能不能发现一些线索。只要五颗神珠分别给对他们五个人,五行阵就能开启。",
        /*17*/ "那我去试试，看看能不能开启此阵。",
        /*18*/ "千万记住，如果给错的话，需要等待一会儿才能再次尝试。所以没一定把握之前不要轻易尝试！",
        /*19*/ "这正是我想要的！希望你能帮助我们五兄弟找齐一套合适的五行神珠。",
        /*20*/ "我虽然有点记不清楚了，但是这个肯定不是我想要的珠子…",
        /*21*/ "五虎需要金铭神珠，三虎需要混沌神珠！",
        /*22*/ "五虎需要巨木神珠，二虎需要沧海神珠！",
        /*23*/ "四虎需要沧海神珠，大虎需要烈焰神珠！",
        /*24*/ "三虎需要沧海神珠，二虎需要烈焰神珠！",
        /*25*/ "五虎需要混沌神珠，大虎需要金铭神珠！",
        /*26*/ "你全部给对了，玄武长老有话对你说！",
        /*27*/ "果真你就是唯一能破五行阵的有缘人，恭喜恭喜！",
        /*28*/ "（还恭喜呢，千辛万苦拿了一块不能用的破石头）",
        /*29*/ "哈哈，怎么不说话呢？不高兴吗？是不是怪本座骗你五行阵内藏有上古魄宝，结果拿到手缺发现是一块烂石头呀。",
        /*30*/ "你可把我耍惨了呦，人家腰都累折了才拿个破烂，我才不干呢，不管哦，你要赔我的！",
        /*31*/ "哈哈哈，将你的烂石头给本座看看如何？",
        /*32*/ "一块烂石头，喏，给你便是。难道你还能将它看成宝贝？",
        /*33*/ "烂石头在玄武长老手里发生了玄异的变化…",
    };
    const char* kM5Pearls[5] = { "金铭神珠", "巨木神珠", "沧海神珠", "烈焰神珠", "混沌神珠" };
    // 五虎各自唯一接受的一颗（_接受珠子 表，顺序=大虎..五虎）
    const char* kM5Accept[5] = { "金铭神珠", "烈焰神珠", "混沌神珠", "沧海神珠", "巨木神珠" };
    const char* kM5Tiger[5] = { "大虎", "二虎", "三虎", "四虎", "五虎" };
    const char* kM5TigerLine[5] = { "五虎需要金铭神珠，三虎需要混沌神珠！",
                                    "五虎需要巨木神珠，二虎需要沧海神珠！",
                                    "四虎需要沧海神珠，大虎需要烈焰神珠！",
                                    "三虎需要沧海神珠，二虎需要烈焰神珠！",
                                    "五虎需要混沌神珠，大虎需要金铭神珠！" };
    int M5TigerIdx(const std::string& n)
    {
        for (int i = 0; i < 5; ++i) if (n == kM5Tiger[i]) return i;
        return -1;
    }
    // 是否找齐五行珠（lua 任务:是否找齐五行珠）—— HasItem 在下方定义，这里前置声明
    bool HasItem(long long rid, const std::string& name, int need);
    bool M5HasAllPearls(long long rid)
    {
        for (int i = 0; i < 5; ++i) if (!HasItem(rid, kM5Pearls[i], 1)) return false;
        return true;
    }
    // 五行珠[x] 标记，存在任务 数据["珠_x"]
    int M5TigerGiven(long long rid, int i)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kQ15Mount5, &d)) return 0;
        std::string key = std::string("珠_") + kM5Tiger[i];
        return (int)d[U(key.c_str())].AsNum();
    }
    void M5SetTigerGiven(long long rid, int i)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kQ15Mount5, &d)) d = LuaValue::Tab();
        std::string key = std::string("珠_") + kM5Tiger[i];
        d.Set(U(key.c_str()), LuaValue::Num(1));
        QuestStore::WriteData(rid, kQ15Mount5, d);
    }
    // 操作时间（60 秒冷却）：存 数据["操作时间"]
    long long  M5OpTime(long long rid)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kQ15Mount5, &d)) return 0;
        return (long long)d[U("操作时间")].AsNum();
    }
    void M5SetOpTime(long long rid, long long t)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kQ15Mount5, &d)) d = LuaValue::Tab();
        d.Set(U("操作时间"), LuaValue::Num((double)t));
        QuestStore::WriteData(rid, kQ15Mount5, d);
    }

    // ---- 坐骑五子任务台词（原文照抄 lua 坐骑5_XX神珠.lua 的 _台词 表） ----
    // 金铭神珠（财神 1-7 / 幽冥地鬼 8-12）
    const char* kM5Gold[12] = {
        "财神大老爷！！",
        "（小混蛋又来了，赶紧躲起来）",
        "别跑呀财神大老爷！",
        "别这么说人家嘛，这次不要你的钱钱，只要接你的金铭神珠玩玩。",
        "财神您可不是如此小气之人哦。",
        "实不相瞒，你来晚一步，金铭神珠已被幽冥地鬼老儿变身成小老头的模样，从看守的童子手中骗走了。",
        "岂有此理，我这就去找他要来。",
        "想要从我这里拿走金铭神珠，也不是不可以，给我1000000两银子这珠子就是你的了！",
        "（破珠子这么贵，坑我呢？）……",
        "想好了没有，1000000两银子拿来，金铭神珠就是你的。",
        "算…算你厉害…我的金铭神珠啊……呜，来人啊，强盗抢劫啦！",
        "谢谢这位爷，金铭神珠现在是你的了，哈哈哈！",
    };
    // 巨木神珠（镇元大仙 1-7 / 王母娘娘 8-11 / 桃花仙 12-18）
    const char* kM5Wood[18] = {
        "哈哈，近日可好，也不抽空看看哥哥我！",
        "别提了，我最近正为巨木神珠上脑筋呢！",
        "巨木神珠！你要那宝物何用？",
        "这个…（虽然有结拜之谊，可关于灵兽村的事情缺不能说给你听）刚才听哥哥的口气，好像知道巨木神珠？",
        "天下之大，哪个地方的灵树还能比的过蟠桃园！",
        "怎么获得，哥哥先说来听听。",
        "哈哈，哈哈哈，我可不知道，什么都不知道。",
        "娘娘，您起色真好，快教教我怎么保养呀！",
        "呵，小滑头，休要胡言乱语。又有什么事情需要老身帮忙呀？",
        "我确实有事找您，想借您的巨木神珠一用，用完马上会还给您的。",
        "巨木神珠被桃花仙保管，你去找她拿吧。",
        "按王母娘娘的本意，姐姐我本该给你，但是…",
        "那姐姐还不快把巨木神珠给我，难道你想违抗王母娘娘的旨意吗？",
        "我也没说不给你，一千年后再来拿吧，王母娘娘可没说几时给你呢。",
        "好姐姐，您就别耍我了，快给了我吧。",
        "你帮我把照顾一下旁边的花苗，等种出了桃花再来找我换取珠子吧。你要是不答应的话，我可就把巨木神珠收起来了哦。",
        "（这么倒霉，遇到这么刁钻的女子）",
        "好漂亮的桃花，谢谢你，巨木神珠拿去吧。",
    };
    // 沧海神珠（东海龙王 1-21）
    const char* kM5Sea[21] = {
        "上次假扮龟千岁骗走我的附魂珠没找你算账，居然还敢送上门来。",
        "龙王息怒，这次我可是来帮你的！",
        "本王深居海底，有什么需要你帮忙的，休得又来框我。",
        "好心你当驴肝肺，告辞！！",
        "等…等等…既然来了，倒不妨说来听听。",
        "哼，不说了。",
        "嘿嘿，刚才是本王冲动，在这赔不是了。",
        "龙王客气了。上次小可迫不得已，内心一直过意不去。所以这次听到一个对龙王不利的消息，特意来会知龙王一声。",
        "过去的事不提，过去的事不提。（这次真是帮我倒也罢了，要是被本王发现什么马脚，定然不放过你！）",
        "龙王宝库可是有一颗沧海神珠？",
        "沧海神珠……小王记得龙宫宝库中确实有这么件宝贝……",
        "（果然不出我所料，沧海神珠确实在这东海龙宫，笨老龙又要上当了，哈哈）前日路过白骨山，偶遇妖怪，偷听得知妖怪们嫌所居低火气太盛，要来你龙宫抢夺这沧海神珠避暑！！",
        "这，可当真？？？",
        "您看我一脸的真诚，像骗你嘛。（哎，我不去演戏实在太浪费了。）",
        "那，你看我这龙宫可抵挡得住？",
        "不行，绝对不行。那妖怪，可是和孙猴子齐名的，厉害着呢。",
        "那可如何是好？",
        "不用着急，我这不是为你排忧解难来了嘛。不如我们将这宝贝拿去送给猴子，不就又做了人情，又避免了祸害？",
        "可我龙宫宝库太大，一时也找不到该死的破珠子在哪呀。",
        "那我可就帮不了你了。（呆龙还不上当，我需欲擒故纵先。）",
        "哎呀，想起来了。这可不就是那沧海神珠嘛！",
    };
    // 烈焰神珠（黄火牛 1-5）
    const char* kM5Fire[5] = {
        "小小把戏，也敢出来卖弄！",
        "这位看官，可不要小瞧人，小的这三昧真火可是烈焰神珠所化，厉害无比，太上老君火炼孙悟空…想当年…",
        "烈焰神珠…！你知道烈焰神珠？（一个地痞都能弄到烈焰神珠，想必十分好得，发达了）",
        "想要知道我是如何得到这烈焰神珠的，你给我100000两银子，我就告诉你。",
        "看在100000两的份上，大爷就告诉你吧，修行得道的赤焰妖身上可能藏有烈焰神珠，我修炼所用的神珠就是我爷爷的爷爷的爷爷在杀赤焰妖无意中得到。",
    };
    // 混沌神珠（马面 1-3 / 绝地魔 4-6）
    const char* kM5Chaos[6] = {
        "哈，上仙来的正好，马面有一事，正想请您帮忙呢。",
        "何事？",
        "我的混沌神珠被绝地魔偷走了，我又打不过他，你帮我去拿回来，顺便教训一下他。",
        "马面嚣张跋涉，本魔偷他神珠也是为了薄惩他一下而已，你为什么要帮马面与我作对？",
        "马面怎么样我可不管，我要的是混沌神珠，给还是不给？？",
        "搞半天原来是想黑吃黑！！虽然你神通广大，本魔可也不是好惹的，让你知道知道强出头的后果！",
    };
    // 先查余额再扣（保证"钱不够"分支正确，等价 lua `玩家:扣除银子(N)` 的返回值）
    long long M5SilverOf(long long rid)
    {
        if (rid <= 0) return 0;
        SQLiteDB db;
        if (!db.Open(ResDbPath().c_str())) return 0;
        SQLiteDB::Rows rows;
        if (!db.Query("SELECT \"银子\" FROM \"角色\" WHERE \"id\" = ?", { (int64_t)rid }, rows) || rows.empty())
            return 0;
        auto it = rows[0].find("银子");
        return it == rows[0].end() ? 0 : SQLiteDB::ToInt64(it->second);
    }
    bool M5TakeSilver(long long rid, int amount)
    {
        if (rid <= 0 || amount <= 0) return false;
        if (M5SilverOf(rid) < amount) return false;
        SQLiteDB db;
        if (!db.Open(ResDbPath().c_str())) return false;
        const bool ok = db.Execute("UPDATE \"角色\" SET \"银子\" = \"银子\" - ? WHERE \"id\" = ? AND \"银子\" >= ?",
                                   { (int64_t)amount, (int64_t)rid, (int64_t)amount });
        if (ok) MoneySignal::Touch();
        return ok;
    }
    // 子任务发珠子 + 删子任务（lua 任务:完成）
    void M5GivePearl(long long rid, const char* q, const char* pearl, std::string* chat)
    {
        ItemStore::AddNamed(rid, pearl, 1);
        QuestStore::DeleteQuest(rid, q);
        if (chat) *chat += std::string("#G【坐骑剧情】得到") + pearl + "。";
    }

    // ==================== 坐骑六「勇往直前」 ====================
    // lua _台词[1..65]（男）原文照抄；女性角色 lua 用 _台词2，差异句见 kM6F
    const char* kM6[65] = {
        /*1 */ "这位小哥，奴家有一事相求，不知能不能应允。",
        /*2 */ "这个，助人原为快乐之本，可我身上尚有要事……",
        /*3 */ "不耽搁太多工夫的！奴家有位妹妹叫罗小蛙，在四圣庄隐居，现在只是想捎就口信给她，可惜奴家体弱……",
        /*4 */ "四圣庄？好巧啊，我正好要去四圣庄办事，既然顺路，那倒不好意思推辞了。你放心，这是包在我身上。",
        /*5 */ "看小哥哥相貌堂堂，又长得虎背蜂腰，定是个非凡人物。姐姐是看在眼里，喜在心理哟。小哥哥……奴家平日也算镇定，今日一见你，不知道为什么，小心肝就急突突的跳个不停，不信，你附耳上来听，扑通，扑通。",
        /*6 */ "姐姐才说的上是美丽妖娆，我见尤怜呢。（这位姐姐美则美矣，就是过于妩媚风骚，还是离她远点吧，免得多生祸端。）",
        /*7 */ "嘻嘻，小哥哥不仅俊俏，嘴也甜呢：看看你，貌若潘安，冠如宋玉，不知道得迷死多少姑娘呢。",
        /*8 */ "姐姐过于考奖了……",
        /*9 */ "我倒是认识很多姐妹，生的那叫一个沉鱼落雁，闭月羞花，不如介绍你们…成就一对鸳鸯也是好的。",
        /*10*/ "姐姐休要乱说，这个我可不答应了，我还有事在身，这就别了。",
        /*11*/ "不急走嘛，晚上留这过宿，我把那姐妹们也叫来，咱们好好喝上几盅。",
        /*12*/ "不了，多谢姐姐美意，还请姐姐也自重。",
        /*13*/ "哼，黄毛小子，还教训起我来了！！！",
        /*14*/ "大胆淫贼，竟敢调戏我的婢妾，看打。",
        /*15*/ "大王切莫伤人性命！",
        /*16*/ "该来的终究会来，孩子，同我讲讲你遇到了什么。",
        /*17*/ "我在四圣庄外遇到的这魔头。叫嚣着“混沌之气，毁天灭地。梦魔降世，永无天日”",
        /*18*/ "梦魔降世，永无天日，原来是他…",
        /*19*/ "这是何意？他就是传说中的修罗？",
        /*20*/ "他岂止是修罗，他是修罗一族中颇有威名的人物，没有人知道他的名字。在传说里，他如梦魇一般挥之不去，行踪莫测。",
        /*21*/ "怪不得…",
        /*22*/ "修罗之祸平息后，梦魇不知所踪。这千万年的时间又不知给予了他怎样的际遇，如今他的修为恐怕已经更上一层楼了。",
        /*23*/ "我愿意去再探他一探。",
        /*24*/ "少侠……",
        /*25*/ "村长何须担心，我是天命之人，既有天命，自然有天助。",
        /*26*/ "哟小哥哥，又来啦。我就知道你会回心转意的，过来和姐妹们快活吧。",
        /*27*/ "无耻之人，不和你多计较，赶紧把梦廣叫来和我再决高下！(好哟，我凭什么和人家打呀。）",
        /*28*/ "既然你执意找死，姐姐我也帮不得你了，可惜这般俊俏的人儿就要灰飞烟灭了。",
        /*29*/ "不知死活的小鬼，上次饶你不死，居然还敢前来。",
        /*30*/ "只要我活看一天，我就为消灭你而努力。（我不来的话，村长会一直0rr -lyyou--！的）",
        /*31*/ "哈，哈哈，哈哈哈，消灭我，就凭你？？哈，真是可笑，我们修罗族是世界最强壮的种族，凭你个小毛孩也妄想消灭我，是不是要活活把我笑死来达到目的呀！！哈哈，你还是回家吃奶去吧，别白白的断送了自己的小命。",
        /*32*/ "我知道你身体强社的像岩石，法力深厚的像汪洋，可是你内心却脆验的像鸡蛋，因为你代表的不是正义！！要知道，这世界上有一样东西叫正义，还有一样东西叫勇气，是它们让我站在了你的面前，同样它们也会帮助我清灭你！（上天保佑正义和勇气如村长所说的一样有用！喃呒阿弥陀佛！）",
        /*33*/ "那就让我见识一下你所谓的正义和勇气吧。修罗~~~~~~~梦魇！",
        /*34*/ "小毛孩还不错，居然能在我梦魇手上撑过十个回合。为让你死的心服口服，就再饶你一次罢。不过你要记住，下次你我再照面之日，就是你小命归西之时。千万要记住，就凭你要想和我梦魔做对，那是没有希望的",
        /*35*/ "你能活看回来，说明你确是天命之人。",
        /*36*/ "我能活命，不是因为强大，而是因为渺小，渺小到他不屑于弄死。天命之人，真的会如我这般渺小吗？",
        /*37*/ "以强胜弱，以大胜小，此乃常理。以小博大，以弱胜强，方是天命。你方才说天命者，有天助，如今我告诉你，确实有天助你。",
        /*38*/ "长夜迟迟，梦置难断，唯有明星不坠，恒照长空，可驱散梦魇。你知道老人星吗，熠熠光辉，亮绝南天。这星君便住在西牛贺洲长寿村。你去找他吧。",
        /*39*/ "你为什么刚才不说……？",
        /*40*/ "梦魇？？那可是修罗族的出色战士，当年我的曾师祖也仅仅能和他战个平分秋色而已。",
        /*41*/ "是的，他很凶悍，可是我必须战胜他。我别无选择！所以，想请您老人家为我祈祷。",
        /*42*/ "哈，咳哦，哈哈一万多年了，还有人记得我这点能耐。般若波多密…",
        /*43*/ "（你得到了南极仙翁的折祷，觉得浑身充满了信心和勇气）",
        /*44*/ "你又来了，莫非迷上了姐姐我？",
        /*45*/ "妖女废话少说，我是找梦魇决一死战的，快叫他出来见我！",
        /*46*/ "大王不是已经在你身后了吗？",
        /*47*/ "啊……（天啊，在我身后出现居然没有意思察觉，这……没事，我是代表上天的，上天是最大的！！）",
        /*48*/ "你来了！",
        /*49*/ "我来了！",
        /*50*/ "你本不该来的！",
        /*51*/ "是的，我本不该来。",
        /*52*/ "可是你还是来了！",
        /*53*/ "恩，我已经站在你的面前。",
        /*54*/ "既然来了，我就要实现我上次的诺言，让你留下性命。",
        /*55*/ "留下一只手行吗？",
        /*56*/ "不行！",
        /*57*/ "何必呢！何苦呢？",
        /*58*/ "你既然敢来，就应该预料到这一下场。不过我很惊讶于你的勇气，是什么驱使你再一次站在我的面前。",
        /*59*/ "因为一些你不会理解的东西就是那些所谓“道”，所谓的“义”么？",
        /*60*/ "何必多费口舌讨论这些虚无缥缈的东西！",
        /*61*/ "那就动手吧！",
        /*62*/ "孩子，别愁眉不展。",
        /*63*/ "可这只是开始……修罗的力量究竟已经强大到什么程度，锁妖碑还能坚持多久……这毕竟只是个开始。",
        /*64*/ "从上一次修罗之战结束那一日起，当下修罗之愚就已经开始了。三界无时无刻不在隐忧之中。当出手时固然须出手，当行乐时却也须及。",
        /*65*/ "去吧，孩子，梦魇已除，安睡去吧。只是留心侧耳听昕晓角，那时候就该起床了。",
    };
    // 女性角色差异句（lua _台词2 与 _台词 不同的那几句）
    struct M6LineF { int seg; const char* line; };
    const M6LineF kM6F[] = {
        { 5,  "哟，好可爱的小妹妹，长的可真水灵！谢谢你不远千里前来送信，赶路辛苦了吧？坐下来喝杯水，姐姐给你擦把汗，扇扇风。" },
        { 6,  "姐姐才说的上是美丽妖娆，我见尤怜呢。（这位姐姐美则美矣，就是过于妩媚风骚，不如我美丽端庄，清纯可爱）" },
        { 7,  "嘻嘻，妹子人美，嘴也甜呢：看看你，面若桃李，肤似凝脂，加上这樱桃小嘴一点点呀，不知道得迷死多少男人呢。" },
        { 8,  "（这姐姐，说话好放肆呀…都不当自己女儿家）姐姐过于考奖了，身体父母所赐，我可没想那么多呢。" },
        { 9,  "父母所赐，所以不能不加以珍惜利用，浪费了去。我认识位大王，年少多金，气宇非凡，不如介绍你们……成就一对鸳鸯也是好的。" },
        { 10, "姐姐再要乱说，妹子可不答应了，小妹还有事在身，这就别了。" },
        { 11, "不急走嘛，晚上留这过宿，我把那大王也叫来，咱们好好喝上几盅。" },
        { 13, "哼，黄毛丫头，还教训起我来了！！！" },
        { 14, "大胆丫头，竟敢欺负我的婢妾，看打。" },
        { 24, "女侠……" },
        { 26, "哟小美人，又来啦。我就知道你会回心转意来何候大王的。" },
    };
    std::string M6Line(int seg, int sex)
    {
        if (seg < 1) seg = 1;
        if (seg > 65) seg = 65;
        if (sex == 2)
            for (const auto& f : kM6F) if (f.seg == seg) return f.line;
        return kM6[seg - 1];
    }

    int Progress(long long rid, const char* q)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) return -1;
        return (int)d[U("进度")].AsNum();
    }
    void SetProgress(long long rid, const char* q, int p)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) d = LuaValue::Tab();
        d.Set(U("进度"), LuaValue::Num(p));
        QuestStore::WriteData(rid, q, d);
    }
    int Talk(long long rid, const char* q)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) return 0;
        return (int)d[U("对话进度")].AsNum();
    }
    void SetTalk(long long rid, const char* q, int p)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) d = LuaValue::Tab();
        d.Set(U("对话进度"), LuaValue::Num(p));
        QuestStore::WriteData(rid, q, d);
    }
    // 十三称「偷吃人参果」是否正在推进（1..16）——用于让同名 NPC 优先走十三称逻辑
    bool GinActive(long long rid)
    {
        if (!QuestStore::HasQuest(rid, kQ13Ginseng)) return false;
        const int p = Progress(rid, kQ13Ginseng);
        return p > 0 && p < 17;
    }
    int GetNum(long long rid, const char* q, const char* key)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) return 0;
        return (int)d[U(key)].AsNum();
    }
    void SetNum(long long rid, const char* q, const char* key, int v)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, q, &d)) d = LuaValue::Tab();
        d.Set(U(key), LuaValue::Num(v));
        QuestStore::WriteData(rid, q, d);
    }

    long long NowSec() { return (long long)std::time(nullptr); }
    // 自检：直接改任务某个键（GDXY2_QUEST_SET 用；仅调试）
    //   任务不在存档里时先按目录生成一条（进度0），方便单机脚本化验证某段详情
    void DebugSetQuestNumRaw(long long rid, const std::string& quest, const std::string& key, int v)
    {
        if (rid <= 0 || quest.empty() || key.empty()) return;
        LuaValue d;
        if (!QuestStore::ReadData(rid, quest, &d))
        {
            const int added = QuestStore::AddQuest(rid, quest, nullptr, 0);
            Log("[QUESTSET] 自动生成任务 %s → %d\n", quest.c_str(), added);
            if (added <= 0) return;
        }
        SetNum(rid, quest.c_str(), key.c_str(), v);
    }
    // 坐骑一：lua 任务更新里的「等 120 秒」——p3→p4、p7→p8，靠对话时的惰性判定
    void TickMount1(long long rid)
    {
        const int p = Progress(rid, kQ15Mount1);
        if (p != 3 && p != 7) return;
        const long long w = (long long)GetNum(rid, kQ15Mount1, "等");
        if (w <= 0 || NowSec() < w) return;
        SetNum(rid, kQ15Mount1, "等", 0);
        SetProgress(rid, kQ15Mount1, p + 1);
        SetTalk(rid, kQ15Mount1, 0);
    }
    // 记录等待时间（GDXY2_STORY15FAST=1 时直接置 0，跳过 120 秒）
    void SetMount1Wait(long long rid, int sec)
    {
        SetNum(rid, kQ15Mount1, "等", std::getenv("GDXY2_STORY15FAST") ? 0 : (int)(NowSec() + sec));
    }

    // 坐骑二：御马小仙甲乙丙丁戊（lua 是 map:添加NPC 动态事件怪，坐标随机）
    bool IsYumaXian(const std::string& npcName)
    {
        return npcName == "御马小仙甲" || npcName == "御马小仙乙" || npcName == "御马小仙丙"
            || npcName == "御马小仙丁" || npcName == "御马小仙戊";
    }
    const char* YumaKey(const std::string& npcName)
    {
        if (npcName == "御马小仙甲") return "御马甲";
        if (npcName == "御马小仙乙") return "御马乙";
        if (npcName == "御马小仙丙") return "御马丙";
        if (npcName == "御马小仙丁") return "御马丁";
        return "御马戊";
    }
    // 返回 0 表示这只还没被找过（同时置 1 记录），1 表示已找过
    int Mount2YumaMark(long long rid, const std::string& npcName)
    {
        const char* key = YumaKey(npcName);
        if (GetNum(rid, kQ15Mount2, key) != 0) return 1;
        SetNum(rid, kQ15Mount2, key, 1);
        return 0;
    }
    int Mount2Found(long long rid)
    {
        int n = 0;
        if (GetNum(rid, kQ15Mount2, "御马甲")) ++n;
        if (GetNum(rid, kQ15Mount2, "御马乙")) ++n;
        if (GetNum(rid, kQ15Mount2, "御马丙")) ++n;
        if (GetNum(rid, kQ15Mount2, "御马丁")) ++n;
        if (GetNum(rid, kQ15Mount2, "御马戊")) ++n;
        return n;
    }
    bool SpendSilver(long long rid, int n)
    {
        SQLiteDB db;
        if (!db.Open(ResDbPath().c_str())) return false;
        SQLiteDB::Row row; bool found = false;
        if (!db.QueryOne("SELECT \"银子\" FROM \"角色\" WHERE \"id\" = ?",
                         { (int64_t)rid }, row, found) || !found)
            return false;
        auto it = row.find("银子");
        if (it == row.end()) return false;
        long long cur = 0;
        if (std::holds_alternative<int64_t>(it->second)) cur = (long long)std::get<int64_t>(it->second);   // arm64 上 int64_t 就是 long，不能写 long long
        else if (std::holds_alternative<int>(it->second)) cur = std::get<int>(it->second);
        else if (std::holds_alternative<double>(it->second)) cur = (long long)std::get<double>(it->second);
        if (cur < n) return false;
        const bool ok = db.Execute("UPDATE \"角色\" SET \"银子\" = \"银子\" - ? WHERE \"id\" = ?",
                                   { (int64_t)n, (int64_t)rid });
        if (ok) MoneySignal::Touch();
        return ok;
    }

    std::string Menu(const std::string& body, const std::string& opt1)
    {
        return body + "\nmenu\n1|" + opt1;
    }
    std::string Menu99(const std::string& body, const std::string& opt1)
    {
        return body + "\nmenu\n1|" + opt1 + "\n99|我只是路过，脸没洗牙也还没有刷呢。";
    }

    bool HasItem(long long rid, const std::string& name, int need)
    {
        std::vector<DbItem> bag;
        if (!ItemStore::LoadBag(rid, bag)) return false;
        int n = 0;
        for (auto& it : bag) if (it.name == name) n += it.count;
        return n >= need;
    }
    bool TakeItem(long long rid, const std::string& name, int need)
    {
        if (need <= 0) return true;
        std::vector<DbItem> bag;
        if (!ItemStore::LoadBag(rid, bag)) return false;
        // lua 口径：背包里不够就一件都不收（items[1]:接受(1) 只在够的时候扣）
        int total = 0;
        for (auto& it : bag) if (it.name == name) total += it.count;
        if (total < need) return false;
        for (auto& it : bag)
        {
            if (it.name != name) continue;
            if (it.count > need) { ItemStore::UpdateCount(it.nid, it.count - need); return true; }
            if (it.count == need) { ItemStore::Delete(it.nid); return true; }
            need -= it.count;
            ItemStore::Delete(it.nid);
            if (need <= 0) return true;
        }
        return true;
    }

    void AddRep(long long rid, int n)
    {
        if (rid <= 0 || n <= 0) return;
        SQLiteDB db;
        if (!db.Open(ResDbPath().c_str())) return;
        db.Execute("UPDATE \"角色\" SET \"声望\" = \"声望\" + ? WHERE \"id\" = ?",
                   { (int64_t)n, (int64_t)rid });
    }

    // 师贡不是角色表列，存在 角色.数据(blob) 的「师贡」键里
    int GetMasterExp(RoleInfo& role)
    {
        return (int)role.DataNumDefault("师贡", 0);
    }
    void AddMasterExp(RoleInfo& role, int n)
    {
        if (n == 0) return;
        const int cur = GetMasterExp(role);
        role.data.Set(U("师贡"), LuaValue::Num(cur + n));
        std::string err;
        RoleSaveData(role, &err);
    }

    bool SpendMasterExp(RoleInfo& role, int n)
    {
        if (n <= 0) return false;
        const int cur = GetMasterExp(role);
        if (cur < n) return false;
        role.data.Set(U("师贡"), LuaValue::Num(cur - n));
        std::string err;
        RoleSaveData(role, &err);
        return true;
    }

    bool GuideFlag(long long rid, const std::string& key)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kGuide, &d)) return false;
        return d.Has(key) && d[key].AsBool();
    }
    void SetGuideFlag(long long rid, const std::string& key)
    {
        LuaValue d;
        if (!QuestStore::ReadData(rid, kGuide, &d)) d = LuaValue::Tab();
        d.Set(key, LuaValue::Bool(true));
        QuestStore::WriteData(rid, kGuide, d);
    }

    // lua 引导_升级检测:一称完成检测：四个标记齐 → 生成 领取称谓 cw=1
    void CheckFirstTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("一称_飞贼")) + GuideFlag(rid, U("一称_食婴鬼")) +
                         GuideFlag(rid, U("一称_手下")) + GuideFlag(rid, U("一称_小孩"));
        if (chat) *chat += "#G一称完成进度 " + std::to_string(done) + "/4。";
        if (done < 4) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(1));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y一称的四个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:二称完成检测：三标记齐 → 生成 领取称谓 cw=2
    void CheckSecondTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("二称_定魂珠")) + GuideFlag(rid, U("二称_水陆")) +
                         GuideFlag(rid, U("二称_心经"));
        if (chat) *chat += "#G二称完成进度 " + std::to_string(done) + "/3。";
        if (done < 3) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(2));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y二称的三个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    void FinishQuest2(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, const char* item, std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        SetGuideFlag(rid, flagKey);
        if (popup)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y二称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        QuestStore::DeleteQuest(rid, q);
        CheckSecondTitle(role, rid, chat, popup);
    }

    // lua 引导_升级检测:三称完成检测：四标记齐 → 领取称谓 cw=3
    void CheckThirdTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("三称_春三十娘")) + GuideFlag(rid, U("三称_山贼")) +
                         GuideFlag(rid, U("三称_夜光珠")) + GuideFlag(rid, U("三称_仙露"));
        if (chat) *chat += "#G三称完成进度 " + std::to_string(done) + "/4。";
        if (done < 4) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(3));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y三称的四个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:四称完成检测：四标记齐 → 领取称谓 cw=4
    void CheckFourthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("四称_天兵")) + GuideFlag(rid, U("四称_琉璃")) +
                         GuideFlag(rid, U("四称_摄魂鬼")) + GuideFlag(rid, U("四称_八戒"));
        if (chat) *chat += "#G四称完成进度 " + std::to_string(done) + "/4。";
        if (done < 4) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(4));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y四称的四个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:五称完成检测：三标记齐 → 领取称谓 cw=5
    void CheckFifthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("五称_名菜")) + GuideFlag(rid, U("五称_玉酒")) +
                         GuideFlag(rid, U("五称_紫霞"));
        if (chat) *chat += "#G五称完成进度 " + std::to_string(done) + "/3。";
        if (done < 3) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(5));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y五称的三个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:六称完成检测：四标记齐 → 领取称谓 cw=6
    void CheckSixthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("六称_孽缘")) + GuideFlag(rid, U("六称_老君")) +
                         GuideFlag(rid, U("六称_思情")) + GuideFlag(rid, U("六称_妖尸"));
        if (chat) *chat += "#G六称完成进度 " + std::to_string(done) + "/4。";
        if (done < 4) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(6));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y六称的四个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:七称完成检测：两标记齐 → 领取称谓 cw=7
    void CheckSeventhTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("七称_神鞭")) + GuideFlag(rid, U("七称_唐僧"));
        if (chat) *chat += "#G七称完成进度 " + std::to_string(done) + "/2。";
        if (done < 2) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(7));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y七称的两个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:八称完成检测：两标记齐 → 领取称谓 cw=8
    void CheckEighthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("八称_妙法")) + GuideFlag(rid, U("八称_金箍"));
        if (chat) *chat += "#G八称完成进度 " + std::to_string(done) + "/2。";
        if (done < 2) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(8));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y八称的两个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:九称完成检测：三标记齐 → 领取称谓 cw=9
    void CheckNinthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("九称_白虎")) + GuideFlag(rid, U("九称_悟空")) +
                         GuideFlag(rid, U("九称_山妖"));
        if (chat) *chat += "#G九称完成进度 " + std::to_string(done) + "/3。";
        if (done < 3) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(9));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y九称的三个任务都完成了，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:十称完成检测：单标记 → 领取称谓 cw=10
    void CheckTenthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        if (!GuideFlag(rid, U("十称_悟空"))) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(10));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y十称已完成，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:十一称完成检测：三标记齐 → 领取称谓 cw=11
    void CheckEleventhTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("十一称_宝物")) + GuideFlag(rid, U("十一称_紫霞")) +
                         GuideFlag(rid, U("十一称_武士"));
        if (chat) *chat += "#G十一称完成进度 " + std::to_string(done) + "/3。";
        if (done < 3) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(11));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y十一称已完成，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:十二称完成检测：三标记齐 → 领取称谓 cw=12
    void CheckTwelfthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("十二称_度亡")) + GuideFlag(rid, U("十二称_身世")) +
                         GuideFlag(rid, U("十二称_老妇"));
        if (chat) *chat += "#G十二称完成进度 " + std::to_string(done) + "/3。";
        if (done < 3) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(12));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y十二称已完成，去找种族对应的领衔人领取称谓吧。";
        }
    }

    // lua 引导_升级检测:十三称完成检测：两标记齐 → 领取称谓 cw=13
    void CheckThirteenthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("十三称_路上")) + GuideFlag(rid, U("十三称_偷吃"));
        if (chat) *chat += "#G十三称完成进度 " + std::to_string(done) + "/2。";
        if (done < 2) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(13));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y十三称已完成，去找种族对应的领衔人领取称谓吧。";
        }
    }

    void FinishQuest13(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                       int rep, int exp, int masterExp, const char* item, int itemCount,
                       std::string* chat, std::string* popup)
    {
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (masterExp > 0) AddMasterExp(role, masterExp);
        if (item && *item) ItemStore::AddNamed(rid, item, itemCount > 0 ? itemCount : 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y十三称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckThirteenthTitle(role, rid, chat, popup);
    }

    // lua 引导_升级检测:十四称完成检测：单标记 → 领取称谓 cw=14
    void CheckFourteenthTitle(RoleInfo& role, long long rid, std::string* chat, std::string* popup)
    {
        const int done = GuideFlag(rid, U("十四称_完成"));
        if (chat) *chat += "#G十四称完成进度 " + std::to_string(done) + "/1。";
        if (done < 1) return;
        if (QuestStore::HasQuest(rid, kClaim)) return;
        if (QuestStore::AddQuest(rid, kClaim, nullptr, 1) > 0)
        {
            LuaValue d;
            QuestStore::ReadData(rid, kClaim, &d);
            d.Set(U("cw"), LuaValue::Num(14));
            QuestStore::WriteData(rid, kClaim, d);
            if (popup) *popup += "#Y十四称已完成，去找种族对应的领衔人领取称谓吧。";
        }
    }

    void FinishQuest14(RoleInfo& role, long long rid, const char* q,
                       int rep, int exp, int masterExp,
                       std::string* chat, std::string* popup)
    {
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (masterExp > 0) AddMasterExp(role, masterExp);
        SetGuideFlag(rid, U("十四称_完成"));
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y十四称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckFourteenthTitle(role, rid, chat, popup);
    }

    void FinishQuest12(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                       int silver, int rep, int exp, int masterExp, const char* item, int itemCount,
                       std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (masterExp > 0) AddMasterExp(role, masterExp);
        if (item && *item) ItemStore::AddNamed(rid, item, itemCount > 0 ? itemCount : 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y十二称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckTwelfthTitle(role, rid, chat, popup);
    }

    void FinishQuest11(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                       int silver, int rep, int exp, int masterExp, const char* item, int itemCount,
                       std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (masterExp > 0) AddMasterExp(role, masterExp);
        if (item && *item) ItemStore::AddNamed(rid, item, itemCount > 0 ? itemCount : 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y十一称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckEleventhTitle(role, rid, chat, popup);
    }

    void FinishQuest10(RoleInfo& role, long long rid, int silver, int rep, int exp,
                       std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        SetGuideFlag(rid, U("十称_悟空"));
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y十称完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + kQ10Nine;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, kQ10Nine);
        CheckTenthTitle(role, rid, chat, popup);
    }

    void FinishQuest9(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, int exp, const char* item,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y九称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckNinthTitle(role, rid, chat, popup);
    }

    void FinishQuest8(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, int exp, const char* item,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y八称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckEighthTitle(role, rid, chat, popup);
    }

    void FinishQuest7(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, int exp, const char* item,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y七称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckSeventhTitle(role, rid, chat, popup);
    }

    void FinishQuest6(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, int exp, const char* item, const char* extraTitle,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (exp > 0) RoleAddExp(role, exp);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        if (extraTitle && *extraTitle)
        {
            bool isNew = false; std::string err;
            AddTitle(role, extraTitle, &isNew, &err);
        }
        SetGuideFlag(rid, flagKey);
        if (popup && rep > 0)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y六称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        std::string err;
        RoleSaveData(role, &err);
        QuestStore::DeleteQuest(rid, q);
        CheckSixthTitle(role, rid, chat, popup);
    }

    void FinishQuest5(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, const char* item, const char* extraTitle,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        if (extraTitle && *extraTitle)
        {
            bool isNew = false; std::string err;
            AddTitle(role, extraTitle, &isNew, &err);
        }
        SetGuideFlag(rid, flagKey);
        if (popup)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y五称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        QuestStore::DeleteQuest(rid, q);
        CheckFifthTitle(role, rid, chat, popup);
    }

    void FinishQuest4(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, const char* item, const char* extraTitle,
                      std::string* chat, std::string* popup)
    {
        if (rep > 0) AddRep(rid, rep);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        if (extraTitle && *extraTitle)
        {
            bool isNew = false; std::string err;
            AddTitle(role, extraTitle, &isNew, &err);
        }
        SetGuideFlag(rid, flagKey);
        if (popup)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y四称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        QuestStore::DeleteQuest(rid, q);
        CheckFourthTitle(role, rid, chat, popup);
    }

    void FinishQuest3(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                      int silver, int rep, const char* item, const char* extraTitle,
                      std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        if (extraTitle && *extraTitle)
        {
            bool isNew = false; std::string err;
            AddTitle(role, extraTitle, &isNew, &err);
        }
        SetGuideFlag(rid, flagKey);
        if (popup)
        {
            char b[256];
            snprintf(b, sizeof b, "#Y三称任务完成，获得%d点声望。", rep);
            *popup += b;
        }
        if (chat) *chat += std::string("#G完成任务：") + q;
        QuestStore::DeleteQuest(rid, q);
        CheckThirdTitle(role, rid, chat, popup);
    }

    void FinishQuest(RoleInfo& role, long long rid, const char* q, const std::string& flagKey,
                     int silver, int rep, const char* item, std::string* chat, std::string* popup)
    {
        if (silver > 0) TaskReward::AddSilver(rid, silver);
        if (rep > 0) AddRep(rid, rep);
        if (item && *item) ItemStore::AddNamed(rid, item, 1);
        SetGuideFlag(rid, flagKey);
        char buf[256];
        snprintf(buf, sizeof buf,
                 "#Y由于你的英勇你在这个世界的名望得到了提升，获得%d点声望值", rep);
        if (silver > 0) snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf),
                                 "和%d两银子。", silver);
        else snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), "。");
        if (popup) *popup += buf;
        if (chat) *chat += std::string("#G完成任务：") + q;
        QuestStore::DeleteQuest(rid, q);
        CheckFirstTitle(role, rid, chat, popup);
    }

    const char* TitleOf(int race, int cw)
    {
        static const char* kTab[4][14] = {
            {"武林新丁","江湖小虾","后起之秀","武林高手","风尘奇侠","无双隐士","世外高人","江湖侠隐","无敌圣者","三界贤君","夕阳武士","神通广大","变化无穷","火眼金睛"},
            {"古灵精怪","魅力精灵","魔幻使者","妖之奇葩","天神煞星","万兽妖灵","混世魔王","三界妖仙","魔神至尊","齐天妖王","夕阳武士","神通广大","变化无穷","火眼金睛"},
            {"仙灵小童","逍遥之仙","陆地飞仙","无极天师","神机真人","降魔金仙","金身尊者","天外飞仙","万圣天尊","九天圣佛","夕阳武士","神通广大","变化无穷","火眼金睛"},
            {"阴曹小鬼","飘渺之魂","幽冥鬼士","勾魂使者","催命判官","阴阳无常","阎罗鬼王","冥灵鬼仙","九幽神君","阴都大帝","夕阳武士","神通广大","变化无穷","火眼金睛"},
        };
        int r = race - 1;
        if (r < 0 || r > 3) r = 0;
        int n = cw - 1;
        if (n < 0) n = 0;
        if (n > 13) n = 13;
        return kTab[r][n];
    }
    bool IsClaimNpc(int race, const std::string& name)
    {
        static const char* kN[4] = {"李世民","九头魔","太白金星","阴长生"};
        int r = race - 1;
        if (r < 0 || r > 3) r = 0;
        return name == kN[r];
    }

    // ---- 领取称谓 cw==8 的实物奖励（lua 领取称谓.lua:126-137）----
    //   lua 原脚本写的是
    //     生成装备 { 名称="龙骨甲", 部位=6, 等级需求=60, 属性要求={"力量",60},
    //                属性={物理吸收=35, 防御=1780, 速度=-25} }
    //   但 沙盒/接口.lua 的 生成装备(t) 只认 名称/等级/序号，等级需求/属性要求/属性 全被忽略，
    //   而且返回的物品对象没人接收、也没进背包 —— 原版这行等于空放。
    //   这里按脚本原本的意图落地：装备数据 = 装备库字段 + 脚本指定的 等级需求/属性要求/基本属性，
    //   再按 lua 物品位置口径放进背包空格。
    struct GiftAttr { const char* key; int value; };

    bool GrantGiftEquip(long long rid, const char* name, int needLevel,
                        const char* reqKey, int reqValue,
                        const GiftAttr* attrs, int attrCount)
    {
        const EquipInfo* info = EquipCatalog::ByName(name);
        if (!info)
        {
            Log("[QUEST] 称谓奖励：装备库没有 %s，跳过\n", name);
            return false;
        }
        LuaValue d = EquipCatalog::BuildData(*info);

        // 等级需求 = {等级, 转生}（lua 装备属性_共用.取等级需求 的 {t.等级, t.转生}）
        LuaValue lv = LuaValue::Arr();
        lv.Add(LuaValue::Num(needLevel));
        lv.Add(LuaValue::Num(0));
        d.Set(U("等级需求"), std::move(lv));

        if (reqKey && reqValue != 0)
        {
            LuaValue req = LuaValue::Arr();
            req.Add(LuaValue::Str(U(reqKey)));
            req.Add(LuaValue::Num(reqValue));
            d.Set(U("属性要求"), std::move(req));
        }

        LuaValue arr = LuaValue::Arr();
        for (int i = 0; i < attrCount; ++i)
        {
            LuaValue one = LuaValue::Arr();
            one.Add(LuaValue::Str(U(attrs[i].key)));
            one.Add(LuaValue::Num(attrs[i].value));
            arr.Add(std::move(one));
        }
        d.Set(U("基本属性"), std::move(arr));

        const int slot = ItemStore::FindFreeBagSlot(rid);
        if (slot <= 0)
        {
            Log("[QUEST] 称谓奖励：背包没有空格，%s 未发放\n", name);
            return false;
        }
        const std::string err = ItemStore::AddItemAt(rid, U(name), 1, slot, d);
        if (!err.empty())
        {
            Log("[QUEST] 称谓奖励：%s 入包失败 %s\n", name, err.c_str());
            return false;
        }
        Log("[QUEST] 称谓奖励：%s → 背包第%d格（等级需求%d 属性要求%s%d 属性%d条）\n",
            name, slot, needLevel, reqKey ? reqKey : "-", reqValue, attrCount);
        return true;
    }

    // 八称：男 → 龙骨甲 + 乾坤帽；女 → 龙鳞羽衣 + 七彩花环；两者都发 魔龙之心
    void GrantTitle8Gifts(const RoleInfo& role, long long rid)
    {
        const int sex = (int)(role.HasData() && role.data.Has(U("性别"))
                                  ? role.data[U("性别")].AsNum()
                                  : role.DBNum("性别"));
        const bool male = (sex == 1);

        static const GiftAttr kBody[] = {
            { "物理吸收", 35 }, { "防御", 1780 }, { "速度", -25 },
        };
        static const GiftAttr kHat[] = {
            { "物理吸收", 35 }, { "命中率", -11 },
        };
        static const GiftAttr kNeck[] = {
            { "附加气血", 2800 }, { "附加魔法", 3800 }, { "物理吸收", 15 }, { "躲闪率", 35 },
        };

        GrantGiftEquip(rid, male ? "龙骨甲" : "龙鳞羽衣", 60, "力量", 60, kBody, 3);
        GrantGiftEquip(rid, male ? "乾坤帽" : "七彩花环", 60, "力量", 60, kHat, 2);
        GrantGiftEquip(rid, "魔龙之心", 70, nullptr, 0, kNeck, 4);
    }
}

namespace StoryQuest
{

bool IsStoryScript(const std::string& script)
{
    return script.find("scripts/task/称谓剧情/") == 0;
}

// lua 任务:任务取详情 → _详情[self.进度 + 1]
//   严格按 lua 的取表语义：进度 >= 段数 时下标越界，lua 脚本 return nil，客户端详情为空。
//   本工程同样返回空串（不夹到末段），任务窗口照 lua 显示空白。
//   少数脚本的 任务取详情 在静态表之外还有运行期拼接，这里按 lua 同口径补：
//     坐骑1_信字当头  → string.format(_详情[n], 等待时间 - os.time())（n = 4 / 8）
//     坐骑5_巨木神珠  → 进度3 且花苗.状态 有值时追加「你的花苗需要#R%s#W…」
//     坐骑5_才智双全  → 进度1 追加 子任务详情（五颗神珠各自进度 / 已找齐）
std::string DetailText(long long roleId, const std::string& questName)
{
    const int p = Progress(roleId, questName.c_str());
    if (p < 0) return std::string();          // 任务不在存档里

    // lua 领取称谓.lua:任务取详情 → _详情[玩家.种族]:format(_称谓表[玩家.种族][self.cw])
    //   _详情 是按「种族」取行的四行表，占位符是当前待领的那个称谓名。
    //   原来这里没有这条脚本，任务窗口只能回落到 QuestCatalog 里抽出来的静态模板——
    //   那条模板写的是人族那一行（金銮殿（64,42）李世民），%s 也没人填（显示「未知」）。
    //   结果非人族玩家被指去找李世民，李世民不接管对话 → 每个称谓都领不到。
    //   这里按 lua 口径用「角色.种族 + 领取称谓.cw」现算。
    if (questName == kClaim)
    {
        static const char* const kClaimLine[4] = {
            "你可以去找#G金銮殿#Y（64,42）#R李世民#W领取",
            "你可以去找#G长安城#Y（86,3）#R九头魔#W领取",
            "你可以去找#G长安城#Y（144,133）#R太白金星#W领取",
            "你可以去找#G长安城#Y（227,17）#R阴长生#W领取",
        };
        int race = 1;
        {
            // 列名用 ASCII 别名取，避免中文字段名比较时的编码歧义
            SQLiteDB db;
            SQLiteDB::Rows rows;
            if (db.Open(ResDbPath().c_str()) &&
                db.Query("SELECT \"种族\" AS r FROM \"角色\" WHERE \"id\" = ?",
                         { (int64_t)roleId }, rows) && !rows.empty())
            {
                const auto it = rows[0].find("r");
                if (it != rows[0].end() && SQLiteDB::ToInt64(it->second) > 0)
                    race = (int)SQLiteDB::ToInt64(it->second);
            }
        }
        if (race < 1 || race > 4) race = 1;
        const int cw = (int)GetNum(roleId, kClaim, "cw");
        // 只把「去找谁」这半句交给 NpcAutoLink 补可点寻路；
        //   称谓名（如「古灵精怪」）在 NPC 表里往往也是一只怪的名字，
        //   整句一起 linkify 会把它包成 #m 链接（点一下跑去傲来国），所以后半句单独拼。
        std::string head = NpcAutoLink::LinkifyNpcNames(kClaimLine[race - 1]);
        return head + std::string("#Y") + TitleOf(race, cw) + "#W的称谓了";
    }

    for (int i = 0; i < kStoryQuestDetailCount; ++i)
    {
        if (questName != kStoryQuestDetailDefs[i].name) continue;
        const int n = kStoryQuestDetailDefs[i].count;
        if (n <= 0) return std::string();
        // lua: return _详情[进度+1] 无 or '' 兜底 → 越界即 nil / 空
        if (p >= n) return std::string();
        const int idx = p;
        std::string line = kStoryQuestDetailDefs[i].lines[idx];

        // 坐骑一：lua 的 %d 是「等待时间 - os.time()」，本工程把截止时间存在 数据["等"]
        if (line.find("%d") != std::string::npos)
        {
            const long long w = (long long)GetNum(roleId, questName.c_str(), "等");
            long long rem = (w > 0) ? (w - NowSec()) : 0;
            if (rem < 0) rem = 0;
            const std::string num = std::to_string((long long)rem);
            size_t at = 0;
            while ((at = line.find("%d", at)) != std::string::npos)
            {
                line.replace(at, 2, num);
                at += num.size();
            }
        }
        // 坐骑5 巨木神珠：进度3 → 花苗状态（lua _花苗状态 = 浇水/施肥/除虫，本工程存 1/2/3）
        if (questName == M5QWood && idx == 3)
        {
            const int st = GetNum(roleId, questName.c_str(), "花苗状态");
            if (st > 0 && st <= 3)
            {
                static const char* const kState[3] = { "浇水", "施肥", "除虫" };
                line += std::string("#r你的花苗需要#R") + kState[st - 1] + "#W，快去照顾一下。";
            }
        }
        // 坐骑5 才智双全：进度1 → 子任务详情（找齐五颗 → 特定文案，否则拼各自进度>0 的详情）
        if (questName == kQ15Mount5 && idx == 1)
        {
            const char* const kBeads[5] = { "金铭神珠", "巨木神珠", "沧海神珠", "烈焰神珠", "混沌神珠" };
            const char* const kSub[5] = { "坐骑5_金铭神珠", "坐骑5_巨木神珠", "坐骑5_沧海神珠",
                                          "坐骑5_烈焰神珠", "坐骑5_混沌神珠" };
            bool all = true;
            for (int k = 0; k < 5; ++k)
                if (!HasItem(roleId, kBeads[k], 1)) { all = false; break; }
            std::string sub;
            if (all)
            {
                sub = "找齐了珠子，该去找#G玄武长老#W了";
            }
            else
            {
                for (int k = 0; k < 5; ++k)
                {
                    if (Progress(roleId, kSub[k]) <= 0) continue;
                    const std::string one = DetailText(roleId, kSub[k]);
                    if (one.empty()) continue;
                    if (!sub.empty()) sub += "#r#r";
                    sub += one;
                }
            }
            if (!sub.empty()) line += std::string("#r") + sub;
        }
        return line;
    }
    return std::string();                      // 没有这份脚本 → 回落目录模板
}

void EnsureByLevel(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    if (rid <= 0) return;
    // 完成检测/派发标记都挂在 引导_升级检测 上；被重置掉就补回来
    if (!QuestStore::HasQuest(rid, kGuide))
        QuestStore::AddQuest(rid, kGuide, nullptr, 0);
    // 等级权威值在「角色数据表」（角色表没有 等级 列），row 只作旧档兜底
    long long lvNow = role.DataNumDefault("等级", 0);
    if (lvNow <= 0) lvNow = role.DBNum("等级");
    const int lv = (int)lvNow;
    if (lv < 10) return;
    if (GuideFlag(rid, U("一称_已派发"))) return;
    if (QuestStore::HasQuest(rid, kQFly) || QuestStore::HasQuest(rid, kQGhost) ||
        QuestStore::HasQuest(rid, kQHand) || QuestStore::HasQuest(rid, kQChild) ||
        QuestStore::HasQuest(rid, kClaim))
        return;

    SetGuideFlag(rid, U("一称_已派发"));
    const char* ks[4] = { kQFly, kQGhost, kQHand, kQChild };
    for (int i = 0; i < 4; ++i)
    {
        QuestStore::AddQuest(rid, ks[i], nullptr, 0);
    }
    if (popup) *popup += "#Y你已达10级，称谓剧情（一称）已开启。";
}

    // 十一称「寻访天宫九仙」：李靖 / 仙女 等同名 NPC 在四称、五称里也有分支，
    // 这里单独提供判定与推进，OnNpcDialog/OnNpcMenu 最前面先让十一称抢到。
    bool IsNineImmortal(const std::string& n)
    {
        return n == "王母娘娘" || n == "哪吒" || n == "二郎神" || n == "李靖" ||
               n == "千里眼" || n == "南天王" || n == "仙女" || n == "太上老君" ||
               n == "嫦娥";
    }
    int MarkNineImmortal(long long rid, const std::string& n)
    {
        SetNum(rid, kQ11Treasure, n.c_str(), 1);
        static const char* kNine[9] = { "王母娘娘", "哪吒", "二郎神", "李靖", "千里眼",
                                        "南天王", "仙女", "太上老君", "嫦娥" };
        int done = 0;
        for (int i = 0; i < 9; ++i)
            if (GetNum(rid, kQ11Treasure, kNine[i]) == 1) ++done;
        return done;
    }

bool OnNpcDialog(RoleInfo& role, const std::string& npcName,
                 std::string* body, std::string* chat, std::string* popup,
                 TransferReq* xfer)
{
    (void)xfer;
    const long long rid = Rid(role);
    Log("[STORY] dialog rid=%lld npc=%s fly=%d ghost=%d hand=%d child=%d\n",
        rid, npcName.c_str(), Progress(rid, kQFly), Progress(rid, kQGhost),
        Progress(rid, kQHand), Progress(rid, kQChild));
    // 十四称「三打白骨精」优先（李靖/嫦娥/太上老君/猪八戒/老妇人/老头等与旧称同名）
    {
        const int pB = Progress(rid, kQ14Bone);
        if (pB >= 0 && pB <= 23)
        {
            if (npcName == "五指山土地" && pB == 0)
            {
                static const char* kL[4] = {
                    "上仙来得正好，小老儿我有一事相求，不知上仙可肯帮忙?",
                    "什么事情呀? ?",
                    "小老儿有一兄弟，在白骨山任土地小职。很久没见，心中甚是想念，但俗务缠身无暇探访。听说上仙西行修真，不知可否请上仙顺路探望，以慰小老儿的思亲之心。",
                    "嗯，思兄心切，这种忙我是一定会帮的，你就放心吧，我一定帮你把话带到",
                };
                int t = Talk(rid, kQ14Bone); if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "去白骨山探望白骨山土地。" : "继续。");
                return true;
            }
            if (npcName == "白骨山土地" && pB == 1)
            {
                static const char* kL[7] = {
                    "啊，你就是白骨山土地吗? ? ",
                    "小老儿正是，不知上仙有何吩咐? ? ",
                    "那个... .五指山土地是你兄弟是吧，他托我带话给你，说他非常想念你，另外叫我来看看你最近情况。",
                    "啊，原来是家兄....真是多谢上仙。",
                    "嗯，那是小事，不过我看...衣衫褴褛，面黄肌瘦，做个土地，没这么惨吧。",
                    "唉，上仙有所不知，白骨山原也是富饶之处，但不知何时出了个妖怪，这妖怪惯会变化，妖法无边。自有此妖后，这山便行人绝迹，飞鸟遁踪，变成这般荒凉模样。",
                    "岂有此理，竟有这种事情，你等着，我去收了它，还你个清净之地。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kL[t], t >= 6 ? "去山里找找妖精的踪迹。" : "继续。");
                return true;
            }
            if (npcName == "女子" && pB == 2)
            {
                *body = Menu("啊，你---你是什么人? ?不是强盗吧? ?奴家丈夫在山北凹里，带几个客子锄田。奴家是去送饭给他们的，不是妖精。",
                             "（继续搜寻）");
                return true;
            }
            if (npcName == "老妇人" && pB == 3)
            {
                *body = Menu("你....你说什么? ? ...荒唐!老身一生吃斋礼佛，行善积德，怎么会是妖精! !",
                             "（继续搜寻）");
                return true;
            }
            if (npcName == "老头" && pB == 4)
            {
                *body = Menu("妖..妖精! ....什么话，老头子女婿在北山锄田，女儿刚去给它们送饭，老头子出来走走，竟然被你说成妖精。我看你才象妖精。",
                             "（回去问问白骨山土地）");
                return true;
            }
            if (npcName == "白骨山土地" && pB == 5)
            {
                static const char* kL[4] = {
                    "上仙， 如何? ?可有斩获? ?",
                    "嗯，这妖精果然有些道行，以我的辩识，也只能隐隐感觉那几人似乎不妥，缠着些妖气，但却看不真切。又怕会误伤无辜好人。",
                    "那....那可如何是好? ? ",
                    "嗯，我想想，对啦，天宫李天王那里有一面#R照妖镜#W，无论什么妖怪，都可以照出原形，等我去借到此镜来，妖怪就无所遁形了。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "去天宫找李靖借照妖镜。" : "继续。");
                return true;
            }
            if (npcName == "李靖" && pB == 6)
            {
                static const char* kL[4] = {
                    "白骨山的妖精? ?天庭早想除灭此妖了，但此妖妖法强大，一直没有合适的人选， 既然你有心除去此妖， 那就交给你办了。",
                    "（......这样就给我个差使)既然如此，还请天王借照妖镜一用。",
                    "照妖镜吗?借给你是没问题，不过....前几天去下界除妖的时候，不小心把它失落在了#R狮驼岭#W，听说现在被#R疯牛怪#W得到了。本来准备这几天就去拿回来既然你要惜，那你就顺便跑一趟吧.",
                    "..............................................",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "去狮驼岭打败疯牛怪。" : "继续。");
                return true;
            }
            if (npcName == "疯牛怪" && pB == 7)
            {
                *body = Menu("疯牛怪，把李靖失落的照妖镜交出来! !",
                             "开战（关闭对话后点击疯牛怪开战）。");
                return true;
            }
            if (npcName == "女子" && pB == 8)
            {
                static const char* kL[3] = {
                    "奴家丈夫在山北凹里，带几个客子锄田。奴家是去送饭给他们的，不是妖精(哼哼，以你那点微蒲道行，能识破我这化身吗? )",
                    "哼哼，妖精，照妖镜照得一清二楚，还想变到什么时候? ?吃我一招!",
                    "可恶，居然被识破了! !我可不是好惹的!",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "开战（关闭对话后点击女子开战）。" : "继续。");
                return true;
            }
            if (npcName == "老妇人" && pB == 9)
            {
                static const char* kL[1] = {
                    "妖..-.妖精! ! .-.什么话，老头子女婿在北山锄田，女儿刚去给它们送饭，老头子出来走走，竟然被你说成妖精。我看你才象妖精。",
                };
                *body = Menu(kL[0], "照妖镜怎么没动静？再去问问土地。");
                return true;
            }
            if (npcName == "老头" && pB == 10)
            {
                static const char* kL[1] = {
                    "妖..-.妖精! ! ...什么话，老头子女媯在北山锄田，女儿刚去给它们送饭，老头子出来走走，竟然被你说成妖精。我看你才象妖精。",
                };
                *body = Menu(kL[0], "照妖镜怎么没动静？去问问李靖。");
                return true;
            }
            if (npcName == "李靖" && pB == 11)
            {
                static const char* kL[5] = {
                    "只照出了妖精一个化身? ?看来这妖精果然不是非凡之物。",
                    "怎么说? ? ?",
                    "照妖镜只能照出一般妖精的本相，如果妖精法力高强，照妖镜就会失去效用。",
                    ".....原来照妖镜还不是百分之百有效啊。那你说怎么办? ?",
                    "不用担心，虽然照妖镜照不出妖精的本相，但只要你找太上老君，用他可以照出妖怪魂魄的#R乾坤八卦镜#W，就一定可以找出这个妖怪。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 4) t = 4;
                *body = Menu(kL[t], t >= 4 ? "去老君丹房找太上老君。" : "继续。");
                return true;
            }
            if (npcName == "太上老君" && pB == 12)
            {
                static const char* kL[3] = {
                    "要找我拿乾坤八卦镜去除妖? ?行啊，不过我有个条件！",
                    "(就知道这老头儿准要刁难一番)说吧，什么条件? ?",
                    "上次你大闹天言，搅乱了时辰，搞得我辛辛苦苦炼制的丹药没有成形，现在我要重新炼制这些丹药，可是有几味配料找不到了，你只要给我找到#R青月灵草#W和#G火凤之眼#W这两味配料，我就把乾坤八卦镜給你",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "去凑齐青月灵草和火凤之睛。" : "继续。");
                return true;
            }
            if (npcName == "太上老君" && pB == 13)
            {
                // lua 称谓14_三打白骨精.lua：进度 13 时任务NPC对话没有专门台词，
                // 配料走「任务NPC给予」（466-499）ALT+G 逐件给，所以这里不给「交出」菜单，
                // 只按「背包里有没有 / 老君已经收过哪一味」给出提示。
                const bool gotGrass = GetNum(rid, kQ14Bone, "寻物_青月灵草") > 0;
                const bool gotEye = GetNum(rid, kQ14Bone, "寻物_火凤之睛") > 0;
                if (gotGrass && gotEye)
                {
                    *body = "（两味配料都齐了，用#YALT+G#W给太上老君换乾坤八卦镜。）";
                    return true;
                }
                std::string miss;
                if (!gotGrass) miss += "#R青月灵草#W";
                if (!gotEye) { if (!miss.empty()) miss += "和"; miss += "#R火凤之睛#W"; }
                *body = "（青月灵草、火凤之睛）还差" + miss +
                        "，找到后用#YALT+G#W给太上老君。#Y(两味配料洛阳药店有售。)";
                return true;
            }
            if (npcName == "老妇人" && pB == 14)
            {
                static const char* kL[2] = {
                    "你....你说什么? ? ....荒唐!老身一生吃斋礼佛，行善积德，怎么会是妖精! ! (不施点手段， 还当我没能耐，你以为那破照妖镜还能有用吗)",
                    "哼哼，妖精，任你妖法通天，还是逃不出我的手掌心，看打! !",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "开战（关闭对话后点击老妇人开战）。" : "继续。");
                return true;
            }
            if (npcName == "老头" && pB == 15)
            {
                static const char* kL[2] = {
                    "....妖精! ...什么.话老头子女婿在北山锄田，女儿刚去给它们送饭，老头子出来走走，竟然被你说成妖精。我看你才象妖精。",
                    "真奇怪，居然乾坤八卦镜都没了反应，这妖精到底是什么成精，居然妖法这么强，再去问问太上老君那老头儿去。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "回去问太上老君。" : "继续。");
                return true;
            }
            if (npcName == "太上老君" && pB == 16)
            {
                static const char* kL[4] = {
                    "你说什么? ?乾坤八卦镜照不出妖怪的行踪，.....这怎么可能。",
                    "事实如此，老君头儿，怎么办? ?",
                    "这... ... .. ..如果连乾坤八卦镜都无法找到妖精，那我也没法子了。",
                    ".........那怎么办.......",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "去天宫逛逛，或许嫦娥有办法。" : "继续。");
                return true;
            }
            if (npcName == "嫦娥" && pB == 17)
            {
                static const char* kL[8] = {
                    "啊，是你，真巧，我正有事想拜托你。",
                    "嫦娥姐姐? ?有什么事情需要我帮忙吗?",
                    "是......那是... ...",
                    "嫦娥姐姐怎么突然害羞起来了。",
                    "是... ..我想请你帮我把这个小东西....带给天蓬...... ",
                    "这....是？？？",
                    "我.. ..我想让天蓬... ..知道我的心.....但是，我身在月言，不能私下凡间所以....",
                    "嘻嘻，嫦娥姐姐这有什么好害羞的，你放心吧，我一定帮你带给那个猪头，嘻嘻。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 7) t = 7;
                *body = Menu(kL[t], t >= 7 ? "收下嫦娥的饰物。" : "继续。");
                return true;
            }
            if (npcName == "猪八戒" && pB == 18)
            {
                static const char* kL[4] = {
                    "这... ...这是嫦娥给我的？？？",
                    "是啊，想不到你这猪头，居然还真能得到嫦娥仙子的心。",
                    "真.是....真是.. .你能帮我带封回信给她吗? ?拜托你，只有你能帮我了。",
                    "受不了你，不用这么肉麻吧，冲着嫦娥仙子，我也会帮你们的啦。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "收下八戒的情书。" : "继续。");
                return true;
            }
            if (npcName == "嫦娥" && pB == 19)
            {
                static const char* kL[10] = {
                    "天蓬的回信? ? .....真是太感谢了....",
                    "哈哈，仙子不用多礼，我大功告成，也可以告辞了。",
                    "请....请等一下，我看你行色匆匆，是有什么要紧事办吗?",
                    "是啊，白骨山有一个妖精，精于变化潜藏之术，我用照妖镜和乾坤八卦镜找了它两次，都被它逃掉了。现在正想其他的办法找它呢。",
                    "这样.....那... ..请把这个东西拿去吧，也.....有些用....",
                    "这是.......? ?",
                    "这是#R清心玉明镜#W。",
                    "#R清心玉明镜#W?广寒宫至宝，可以照出生灵本心的清心玉明镜? ?",
                    "是的，也许... .它可以帮你找到妖怪的形迹。",
                    "对呀，我怎么没想到呢，找到本心，也就找到妖怪了嘛。真.是....太感谢你了仙子。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 9) t = 9;
                *body = Menu(kL[t], t >= 9 ? "拿清心玉明镜去除妖。" : "继续。");
                return true;
            }
            if (npcName == "老头" && pB == 20)
            {
                static const char* kL[3] = {
                    "妖...妖精! ! .....什么话老头子女婿在北山锄田，女儿刚去给它们送饭，老头子出来走走，竟然被你说成妖精。我看你才象妖精。 (哼，可恶，我就不信这次你还能看出我来)",
                    "妖精，邪不胜正，随你变化多端，也逃不过这一次，看招!",
                    "这... ..居然还能找到我，我和你拼了!",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "开战（关闭对话后点击老头开战）。" : "继续。");
                return true;
            }
            if (npcName == "白骨山土地" && pB == 21)
            {
                static const char* kL[8] = {
                    "唉，是的，其实，这妖怪应该算是白骨仙的姐妹。",
                    "啊....?? ? ...-.这是怎么回事? ?",
                    "这白骨山中有个白骨洞，当年天地纯阴之气在洞中借白骨成形，化为白骨仙，同时还生出一个粉骷髅来。",
                    "粉骷髅？？",
                    "对，这粉骷髅分走了白骨仙的阴气，但因为阴气微弱，因此在洞中受日月精华，数千年后才成人形。而这时.....白骨仙早已经和孙悟空在三界之间闹得天翻地覆。",
                    "原来是这样...难怪这妖精对白骨仙怨恨不已，那白骨洞在哪里?",
                    "那白骨洞自这妖精成形后便被妖精的纯阴妖气遮蔽起来，谁也不知所在。小老儿我想，要破除这妖气，需得去找白骨仙才行。",
                    "好，那我就再去凤巢走一趟。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 7) t = 7;
                *body = Menu(kL[t], t >= 7 ? "去凤巢找小白。" : "继续。");
                return true;
            }
            if (npcName == "小白" && pB == 22)
            {
                static const char* kL[7] = {
                    "是你，我感谢你解脱了孙悟空，这样哪怕我的肉身在这里受前熬，我的心里也好受得多。今天来找我有什么事吗?",
                    "我今天来找你，是想问问你，知道粉骷髅吗?",
                    "啊....粉骷髅...你...",
                    "是的，她在白骨山为害众生，我因为破不了她的纯阴妖气，所以来寻求你的帮助。",
                    "是因为我.....她才变成妖的，如果当年我能多分给她一些纯阴之气，也许......她不会变成这样.....",
                    "但是... ....",
                    "我明白. .你是想知道怎么破解遮蔽白骨洞的纯阴妖气吧，这是我的头钗，上面附有我的纯阴妖气，你只要拿着它，就可以进到那洞中了。",
                };
                int t = Talk(rid, kQ14Bone); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kL[t], t >= 6 ? "收下白骨仙的头钗。" : "继续。");
                return true;
            }
            if (npcName == "白骨精" && pB == 23)
            {
                static const char* kL[1] = {
                    "这头钗，是那个贱人，我知道了，一定是那个贱人给你的，让你来消灭我是吧。哼，那个贱人，果然. .我不会让她如愿的，你别以为我怕了你，谁死谁活还不知道呢! !",
                };
                *body = Menu(kL[0], "开战（关闭对话后点击白骨精开战）。");
                return true;
            }
        }
    }

    // 坐骑一「信字当头」优先（至尊小宝/白衣文士/冰熊守卫/麒麟村长/赵大/钱二/东海龙王/贾有钱）
    TickMount1(rid);
    {
        const int pM = Progress(rid, kQ15Mount1);
        if (pM >= 0 && pM <= 18)
        {
            if (npcName == "至尊小宝" && pM == 0)
            {
                static const char* kL[2] = {
                    "你来了，我正好有事找你帮忙，斧头帮门口前段时间来了个白衣文士，帮里的兄弟没少受他欺负，你帮我去赶走他。",
                    "没问题，交给我！",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "去斧头帮门口找白衣文士。" : "继续。");
                return true;
            }
            if (npcName == "白衣文士" && pM == 1)
            {
                static const char* kL[5] = {
                    "喂，你就是那个屈服小宝的家伙吧？（看样子似乎不是坏人。）",
                    "终于来了个稍微像样一些，你是他们的首领吧？",
                    "我只是打抱不平的路人，看你浑身伤痕累累的，不如先坐下来吃个包子喝杯茶？",
                    "哼！废话不用多说，动手吧！",
                    "看来话不投机……既然如此，就等打完再说吧！",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 4) t = 4;
                *body = Menu(kL[t], t >= 4 ? "开战（关闭对话后点击白衣文士开战）。" : "继续。");
                return true;
            }
            if (npcName == "白衣文士" && pM == 2)
            {
                static const char* kL[13] = {
                    "吼……",
                    "胜败乃兵家常事，输给我也未必是什么丢脸的事，叫两声发泄一下纵然是好，但也不要叫得那么大声嘛。吓坏我不要紧，但要是吓坏小朋友们就不好了。",
                    "哼，为何要与异类勾结谋害与我？",
                    "我的族人深受妖孽残害，我怎会帮助它们加害于你？况且你身受重伤，我真要杀你易如反掌，何必那么多废话。",
                    "哎，看来是误会你了。我本是灵兽村中白虎护卫，为了追捕叛逃的族人，阻止他们为祸地方我才来到这里，却不料遭到妖魔暗算，不能铲除那些祸害，实在心有不甘啊……",
                    "我曾在此处除去一些作乱的白虎，不知道是否是你说的叛徒？",
                    "啊？那些白虎虽说没有通天本领，但真要收服他们也相当棘手，我追了他们三天三夜才跟到这里来。",
                    "举手之劳罢了，哈哈……",
                    "既然祸害已除……看你也不是淮染。在下有一不情之请，是否能劳烦尊驾……",
                    "男子汉大丈夫，说话不要婆婆妈妈的。只要不是杀人越货，谋财害命，夺人所爱，伤天害理……而且，还要是我力所能及的事情，我一定尽力而为的。",
                    "我现在身负重伤，无力回去禀报族长事情经过。待我写一封亲笔书信予你，劳烦帮我送到我居住的灵兽村，亲手将书信交给麒麟村长。灵兽村位于冰天雪地的北俱芦洲冰窟内，门口有一直巨大的冰熊看守着，只要拿着我的书信表明来意即可通行无阻。",
                    "我还以为什么事情，仅仅送信罢了。",
                    "好，那就请稍等片刻！",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 12) t = 12;
                *body = Menu(kL[t], t >= 12 ? "等他写好书信。" : "继续。");
                return true;
            }
            if (npcName == "白衣文士" && pM == 3)
            {
                *body = Menu("书信尚未写好，请再稍等片刻。", "（等待书信）");
                return true;
            }
            if (npcName == "白衣文士" && pM == 4)
            {
                static const char* kL[2] = {
                    "此事就劳烦你了，不胜感激。",
                    "小事一桩，就借送信前往灵兽村一游吧。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "收下白虎的亲笔书信。" : "继续。");
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 5)
            {
                static const char* kL[2] = {
                    "哪里来的狂徒，竟敢擅闯灵兽圣地，还不束手就擒！",
                    "等等！我是……",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "开战（关闭对话后点击冰熊守卫开战）。" : "继续。");
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 6)
            {
                static const char* kL[6] = {
                    "我是受白虎守卫之托，到灵兽村送信来的。（还是不要说白虎伤重之事，免得又要再打一架。）",
                    "口说无凭，且将书信给我看看！",
                    "受人之托，岂能随便说看就看？",
                    "不需担心，村内的书信往来都有记号，凭肉眼是难以察觉的。",
                    "暂且信你，看完还我！给！",
                    "嗯！确是白虎护卫的亲笔书信，你再这里等着，待我命人禀报村长。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 5) t = 5;
                *body = Menu(kL[t], t >= 5 ? "等他禀报村长。" : "继续。");
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 7)
            {
                *body = Menu("禀报完了自然会叫你，急什么。", "（等待禀报）");
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 8)
            {
                static const char* kL[2] = {
                    "村长命我转告于你，让你此刻前往村长屋找他。",
                    "（让我等这么久，真麻烦……）",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "去村长屋找麒麟村长。" : "继续。");
                return true;
            }
            if (npcName == "麒麟村长" && pM == 9)
            {
                static const char* kL[3] = {
                    "你就是白虎所说的麒麟村长？",
                    "正是，听说你带来了一封白虎护卫的亲笔书信，可否先将其交予我？",
                    "我来这里的目的就是送信，等我将书信那给你。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "把白虎的亲笔书信交给麒麟村长。" : "继续。");
                return true;
            }
            if (npcName == "麒麟村长" && pM == 10)
            {
                *body = Menu("（白虎的亲笔书信）书信在此，请村长过目。", "交付书信。");
                return true;
            }
            if (npcName == "麒麟村长" && pM == 11)
            {
                static const char* kL[8] = {
                    "阁下看老夫这灵兽村风光如何？",
                    "灵兽村冰雪筑成，巧夺天工，实在是美不胜收啊！！",
                    "阁下可以如此认为最好，老夫有意邀请阁下在灵兽村住个十年八年，想必也不会反对吧？？",
                    "十年八年……村长这是要软禁在下吗？？",
                    "话不能这么说，老夫也是迫于无奈，灵兽村的秘密是无论如何不可让外人得知的。",
                    "保守秘密的心情在下能够理解，但是也不能限制他人的自由。作为一名长者，您怎可这般对我？",
                    "这个……也罢……只要阁下答应保守灵兽村的秘密不向任何人提起，老夫马上亲自送你出去。",
                    "这个自是当然，请村长放心！",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 7) t = 7;
                *body = Menu(kL[t], t >= 7 ? "告辞，前往北俱芦洲。" : "继续。");
                return true;
            }
            if ((npcName == "赵大" || npcName == "钱二") && pM == 12)
            {
                static const char* kL[12] = {
                    "哈，那件神兵，了得！！拿在手中一闪一闪的，俺活了大半辈子，可也没见过这么神奇的宝物。",
                    "要是拿到了那件神兵，我这一辈子可就不用干活啦！",
                    "你个没出息的钱二……有了那件宝物，也许我就可以变的法力无边，上天入地，无所不能了，到时候要钱有钱，要田有田，哈哈哈……",
                    "打扰了，在下刚才不慎听到二位大哥的谈话，听说有神奇的宝物……",
                    "就你这样子也想染指宝物，走开走开，一头凉快去。",
                    "你……",
                    "钱二，怎么可以如此说话。他想知道关于神兵的事情，我们说给他听便是。",
                    "（还是年长的有礼貌，说话比较中听）谢……",
                    "哎，别急谢。要想知道关于神兵的事情，你得先帮我一个小忙。",
                    "你想要我帮什么忙？杀人越货、谋财害命、夺人所爱、伤天害理……力所不能及的事情我可不做。",
                    "哈哈，你不要害怕，我一把年纪了，缺德的事情也是不做的。你要是能东海龙王那要一颗#G避水珠#W，我就告诉你宝物的秘密。",
                    "嘿嘿，还以为什么天大的事，只不过是举手之劳的小忙而已。两位请稍等片刻，我去去就来。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 11) t = 11;
                *body = Menu(kL[t], t >= 11 ? "去东海龙宫找东海龙王。" : "继续。");
                return true;
            }
            if (npcName == "东海龙王" && pM == 13)
            {
                static const char* kL[7] = {
                    "如此圣地，岂能容你等踏入！还不滚开！",
                    "龙王，每次见面都说这句话烦不烦啊？也不换点新鲜的。",
                    "啊，原来是你啊，不知今日到来有何贵干？",
                    "听说龙宫内有一宝物避水珠，凡人用了可在水中畅游不致窒息，可否赠予我一颗？",
                    "避水珠……龙宫内确实有这么一件宝贝……但本王公务繁忙，不便与你同去。不过须找到夜明珠，才可在龙宫内找到避水珠。",
                    "待我自己去即可，不必劳烦龙王大驾了。",
                    "不过宝贝都有鱼怪守护，你前去拿的时候须多加小心。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kL[t], t >= 6 ? "使用夜明珠在龙宫搜寻避水珠。" : "继续。");
                return true;
            }
            if (npcName == "东海龙王" && pM == 14)
            {
                *body = Menu("（夜明珠）借着夜明珠的光，避水珠的方位隐隐浮现，却有鱼怪守着……",
                             "使用夜明珠搜寻避水珠（会遇鱼怪）。");
                return true;
            }
            if (npcName == "赵大" && pM == 15)
            {
                *body = Menu("赵大，这是你要的避水珠，该说说神兵的事了吧？", "交付避水珠给赵大。");
                return true;
            }
            if ((npcName == "赵大" || npcName == "钱二") && pM == 16)
            {
                static const char* kL[7] = {
                    "既然这位小东西找到了避水珠，钱二你就把神兵的事情告诉他吧。",
                    "说到那件神兵，可真是件好东西……这个可不是吹，你见到就知道它的神奇了……",
                    "哈哈，钱二你就别卖关子了，直接告诉他神兵在哪吧！",
                    "嗯，这不就要说到了么。这神兵乃是洛阳城的贾有钱所有，他放出话来，谁能回答出他的问题，那件盖世神兵可就归谁。",
                    "（想我走南闯北，上天入地，什么没见过，回答个问题难不倒我。）",
                    "另外我再奉送你一个消息：爱财如命的何老才也放出话来，谁能帮他找到自幼失散的女儿，他将会给予重重的赏赐。",
                    "那就谢谢两位了，在下先行告辞。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kL[t], t >= 6 ? "去洛阳城找贾有钱。" : "继续。");
                return true;
            }
            if (npcName == "贾有钱" && pM == 17)
            {
                static const char* kL[12] = {
                    "你就是钱二所说的贾有钱？",
                    "这位，你也是为了神兵而来的吧？？？",
                    "不敢不敢，在下只是好奇而已。",
                    "哈哈，不用客套，神兵就在此处，只要你回答上我的问题，它就是你的！",
                    "（好一把神兵，果真是件罕见的宝物，也算没有白来一趟）那就请赐教……",
                    "哈哈，这个世间有一群修行得道的灵兽，不知道你听没听说过？只要你说出它们居住的场所，这件神兵就归你啦！！",
                    "（答应麒麟村长的事不可食言，看来这神兵我是没份了。）东西虽好，可惜在下走南闯北，也算见过不少世面，可这灵兽却连听也未曾听过，更不要说它们在哪了。可惜这神兵与我无缘，唉……",
                    "小子，你想蒙谁。其实我已经知道你去过灵兽村，现在告诉爷爷灵兽村在哪，神兵还是你的。要不……嘿嘿，爷爷请你吃板刀面！",
                    "（我去过灵兽村的事情怎么会被外人得知？先套套他的话！）在下是真的不知啊，不知你是从哪听说我去过灵兽村的消息！",
                    "你还给我水仙不开花————装蒜！再给你一次机会：说还是不说？",
                    "哎，看到这神兵我本来想说，但是我又答应过朋友不能说。人生苦短，如若连诚信都守不住，那就白活一世了。",
                    "哼，看来不教训教训你是不会说的了！",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 11) t = 11;
                *body = Menu(kL[t], t >= 11 ? "开战（关闭对话后点击贾有钱开战）。" : "继续。");
                return true;
            }
            if (npcName == "贾有钱" && pM == 18)
            {
                static const char* kL[8] = {
                    "英雄请住手，容小的慢慢讲来。",
                    "打不过才叫停手，以为大爷是好欺负的吗？你们从哪里得知灵兽村的，快快说来还可以饶你不死！",
                    "英雄息怒，我本是灵兽村的村民，因为不相信您能帮我们保守秘密，才特意变身来试探于您。没想到英雄如此言而有信，实在惭愧啊！请英雄饶恕我的冒犯之罪。",
                    "罢了，诚信那是最基本的本质，遵守诺言亦是份内之事，你们也太小看我了。",
                    "说来容易做来难，英雄实在令人佩服。这神兵乃是我灵兽村的秘宝，可借灵气幻化为形。此番试探令我等心悦诚服，为表歉意这件神兵就送给英雄吧！",
                    "咦？这神兵怎么是个鸡蛋？",
                    "这蛋不是普通的蛋，而是可孵化灵兽幼子的兽丹，英雄可找到灵兽村守护神帮忙孵化。",
                    "喔，真要能孵化灵兽我就先谢谢了，若是孵不醋回来我可要再来找你们麻烦，就此别过。",
                };
                int t = Talk(rid, kQ15Mount1); if (t < 0) t = 0; if (t > 7) t = 7;
                *body = Menu(kL[t], t >= 7 ? "收下灵兽蛋。" : "继续。");
                return true;
            }
        }
    }

    // 坐骑二「惩恶扬善」——NPC 全是地图固定 NPC（青龙长老 1374 / 灵兽大仙 1092 / 灵兽仙 1236 /
    // 蛤蟆精 1131 / 小马仙 1199 / 御马小仙甲乙丙丁戊 1199（lua 就是动态事件怪））
    {
        const int pM2 = Progress(rid, kQ15Mount2);
        if (pM2 >= 0 && pM2 <= 12)
        {
            if (npcName == "青龙长老" && pM2 == 0)
            {
                static const char* kL[9] = {
                    "师门不辛啊……唉……真是造孽……",
                    "为何唉声叹气？不知在下能否帮上一些小忙，略进微薄之力。",
                    "唉阁下有所不知，老夫有一名劣徒不甘忍受寂寞，逃到傲来国化身成灵兽大仙，纠集了若干小妖为祸一方，我正为此烦恼不已。",
                    "可是要效仿白虎护卫，来个大义灭亲？？（好好的一座灵兽村，为何会有那么多村民叛逃到人间，成为祸害一方的妖怪，这可真是奇怪了！）",
                    "一则此去路途遥远，我身担长老重任，不便轻易出村。二则就是……唉……",
                    "二则可是长老于心不忍？？",
                    "说来可羞煞老夫，这劣徒自幼跟随于我，实在是不忍心……",
                    "长老不必难过，不如在下前往一试，看能否规劝您那徒弟，长老认为如何？",
                    "如此甚好，那就拜托啦！自己千万要小心……切勿伤了他的性命……",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 8) t = 8;
                *body = Menu(kL[t], t >= 8 ? "去傲来国找灵兽大仙。" : "继续。");
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 1)
            {
                static const char* kL[7] = {
                    "来者何人？见到本大仙还不下跪！",
                    "好你个灵兽仙大仙，以为穿上道袍就不认得你了？你再这里作威作福，可有曾想过辛苦养育你的师傅！",
                    "哼！你一个外人拼什么管别人的家事？还有为何你怎会知道我与师傅之事？",
                    "你师傅青龙已经将事情原委告知于我，若你还有良知此番就给我回灵兽村见你师傅。",
                    "灵兽村寂寞清苦，有什么好回的。你不见我在此多么逍遥快活，等我安定下来去把师傅也接来共享富贵。",
                    "真是顽冥不化，别说你师傅，我都快被你气死了。我这就替你师傅教训教训你！",
                    "哼有能耐在我手下逃命再说吧！",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kL[t], t >= 6 ? "开战（关闭对话后点击灵兽大仙开战）。" : "继续。");
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 2)
            {
                static const char* kL[3] = {
                    "看在你师傅的份上，这次就薄惩于你，快快和我回去像你师傅谢罪。",
                    "你还是杀了我吧，我死也不会再回到那个寂寞清苦的灵兽村！",
                    "（看来青龙长老这位劣徒本性还不坏，可就是不愿意回灵兽村，这可怎么是好？对了他也是灵兽，我何不去问问灵兽仙老儿有何高招。）",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "去找灵兽仙问问。" : "继续。");
                return true;
            }
            if (npcName == "灵兽仙" && pM2 == 3)
            {
                static const char* kL[14] = {
                    "灵兽老儿，灵兽老儿。",
                    "哈哈，什么风把你吹来了，可是又遇到什么麻烦事情了？",
                    "麻烦事倒是有，不过不是我的。",
                    "不是你的……难道是我的不成！",
                    "不错，正是你的。",
                    "这话怎讲？",
                    "哼，傲来国有位灵兽大仙，在那作威作福，为祸一方，你可知罪？",
                    "这个……灵兽大仙和小老儿可没有关系，何罪之有啊？？",
                    "（这老头倒也好骗，看来被我蒙住了，再糊弄糊弄他，到时候害怕他不帮我？）一个是灵兽仙，一个是灵兽大仙，他们非亲既故，恐怕是你的儿孙辈吧？就算和你没瓜葛，用你的名字为祸，也要治你个疏于职守的罪名。",
                    "玩笑可乱开不得啊……这可如何是好，还请您设法帮帮小老儿。",
                    "哈哈……就我们俩的交情，当然会帮了。不过……为了替你澄清，总要抓他个活口。打死他不难，可是要生擒就……",
                    "要生擒他？这也不难。小老儿有一直羊脂玉净瓶，秩序拿它对准那灵兽大仙高呼其名，只要他一答应，就会被装入瓶中。",
                    "（没想到这老头还有这么件宝贝，这下就简单啦）有什么羊脂玉净瓶就快拿来，我这就把灵兽大仙给抓了去。",
                    "前些日小老儿到狮驼岭收妖，不慎讲羊脂玉净瓶失落在了狮驼岭，听说现在被蛤蟆精得到了。碰巧这几天没空去拿，还请你再跑一趟吧。",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 13) t = 13;
                *body = Menu(kL[t], t >= 13 ? "去狮驼岭找蛤蟆精。" : "继续。");
                return true;
            }
            if (npcName == "蛤蟆精" && pM2 == 4)
            {
                static const char* kL[9] = {
                    "有了这个羊脂玉净瓶，在狮驼岭我就不用再低声下气啦，呱呱呱……",
                    "蛤蟆精，这个羊脂玉净瓶听说是灵兽仙的宝贝，怎么落到你手上？",
                    "东西掉在地上，我捡到的就是我的，你想干嘛？",
                    "没有没有，我是说，有一个小孩子离家出走了，我要把这个小孩子带回去。可小孩子怎么不愿意回家，这个羊脂玉净瓶呢……",
                    "我的！",
                    "我知道！不过其实是这个瓶子的主任答应把它借给我，然后他不小心将瓶子丢在狮驼岭了，再然后呢瓶子就被你捡了，再再然后呢我就来找你要这个瓶子……明白了吗？",
                    "明白了，你是神经病，而且是一个想骗我瓶子的神经病！",
                    "（看来要想说服蛤蟆精要比对牛弹琴难的多了。迫于无奈只好……）既然你不肯交出来，那我唯有用抢的了。",
                    "不给你就用抢的，你不去当强盗确实有失天分，呱呱呱……",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 8) t = 8;
                *body = Menu(kL[t], t >= 8 ? "开战（关闭对话后点击蛤蟆精开战）。" : "继续。");
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 5)
            {
                static const char* kL[5] = {
                    "灵兽大仙！！",
                    "…… …… …… …… ……",
                    "灵兽大仙！！",
                    "你当我是傻瓜啊，羊脂玉净瓶的功用谁人不是知，要杀就杀，不要来啰嗦。",
                    "（破烂东西，灵兽老儿你可把我坑苦了）",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 4) t = 4;
                *body = Menu(kL[t], t >= 4 ? "回去找灵兽仙理论。" : "继续。");
                return true;
            }
            if (npcName == "灵兽仙" && pM2 == 6)
            {
                static const char* kL[6] = {
                    "灵兽老儿你给我出来！！",
                    "可是把那假冒的灵兽大仙逮到了来报喜的？",
                    "报你个头，你的破宝贝压根就不灵。",
                    "这绝不可能，小老儿的宝贝是从太上老君手上得来，可是百试不爽。当年要不是金角大王和银角大王太笨，险些连齐天大圣都被它拿住。",
                    "坏就坏在它百试不爽，大家都知道它的功效，我怎么叫那灵兽大仙都不答应，再灵又有什么用处。",
                    "阁下暂且息怒，听说小马仙有一种糊涂虫，可使人神志不清，你去要一只来给那灵兽大仙用上，再叫他名字不就行了。",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 5) t = 5;
                *body = Menu(kL[t], t >= 5 ? "去御马监找小马仙。" : "继续。");
                return true;
            }
            if (npcName == "小马仙" && pM2 == 7)
            {
                static const char* kL[3] = {
                    "糊涂虫呀，这儿可多了……可使我正和小仙们一起抓迷藏呢。这样子吧，我去帮你抓糊涂虫，你去帮我找小朋友好不好？要在十分钟内找齐五个小朋友哦。",
                    "哥哥帮你找就是，但你可得把糊涂虫抓到哦。",
                    "哥哥放心，等你找到小仙们就抓到了。",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "去御马监找五个御马小仙。" : "继续。");
                return true;
            }
            if (npcName == "小马仙" && pM2 == 8)
            {
                *body = "糊涂虫等我抓到啦……你先把五个小朋友找齐吧。（已找到 "
                        + std::to_string(Mount2Found(rid)) + "/5）";
                return true;
            }
            if (npcName == "小马仙" && pM2 == 9)
            {
                *body = Menu("真厉害，这都让你找到了。", "向小马仙要糊涂虫。");
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 10)
            {
                if (HasItem(rid, "糊涂虫", 1))
                    *body = Menu("头怎么突然好晕？（把糊涂虫丢给灵兽大仙）", "把糊涂虫给它。");
                else
                    *body = "请先拿到#G糊涂虫#W。";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 11)
            {
                static const char* kL[4] = {
                    "头怎么突然好晕？",
                    "灵兽大仙！！",
                    "哎，我在这呢！！#Y（光华一现，只见灵兽大仙身影一闪，已被装入羊脂玉净瓶中。）",
                    "（总不辱使命，赶紧带他回去见青龙长老吧！）",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kL[t], t >= 3 ? "把羊脂玉净瓶交给青龙长老。" : "继续。");
                return true;
            }
            if (npcName == "青龙长老" && pM2 == 11)
            {
                if (HasItem(rid, "羊脂玉净瓶", 1))
                    *body = Menu("长老，劣徒已经装入羊脂玉净瓶中带回来了。（交付羊脂玉净瓶）",
                                 "把羊脂玉净瓶交给青龙长老。");
                else
                    *body = "请先拿到#G羊脂玉净瓶#W。";
                return true;
            }
            if (npcName == "青龙长老" && pM2 == 12)
            {
                static const char* kL[5] = {
                    "这次仰仗阁下帮忙，劣徒才没酿成大错。",
                    "长老您不必客气，他现在想明白了？",
                    "劣徒就是劣徒，虽然明白了，与妖怪为伍鱼肉百姓是不对的，可是怎么都不愿意长期呆在这灵兽村，待我再调教时日让其回心转意。阁下为人善良，无私帮助他人，实乃道德高尚。",
                    "长老过奖了，助人为乐乃快乐之本，何以有高尚之说？",
                    "哈哈……老夫此处有灵兽蛋一颗，借此赠与阁下了表谢意。",
                };
                int t = Talk(rid, kQ15Mount2); if (t < 0) t = 0; if (t > 4) t = 4;
                *body = Menu(kL[t], t >= 4 ? "收下灵兽蛋。" : "继续。");
                return true;
            }
            if (IsYumaXian(npcName) && pM2 == 8)
            {
                if (Mount2YumaMark(rid, npcName) == 0)
                    *body = Menu("嘻，大哥哥抓迷藏好厉害哦，这就是糊涂虫了，拿好了呀。",
                                 "找到御马小仙" + npcName.substr(npcName.size() - 1) + "。");
                else
                    *body = "你已经找过我了";
                return true;
            }
        }
    }

    // 坐骑三「义薄云天」——全部固定 NPC（嬷嬷 1368 / 白虎长老 1371 / 青龙长老 1374 /
    // 千年巨鳄 1173 大唐边境 / 无名小妖 1192 凤巢七层）
    {
        const int pM3 = Progress(rid, kQ15Mount3);
        if (pM3 >= 0 && pM3 <= 7)
        {
            if (npcName == "嬷嬷" && pM3 == 0)
            {
                static const char* kL[2] = {
                    "呜，呜呜，小白虎他……他……",
                    "嬷嬷，小白虎怎么了！！他怎么既不会动，也不会说话了？？",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "去找白虎长老问问。" : "继续。");
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 1)
            {
                static const char* kL[3] = {
                    "长老，长老，白虎护卫的徒弟小白虎失魂了，你知道吗？",
                    "…… …… ……",
                    "（白虎长老支支吾吾的不肯说话，找青龙长老去问问。）",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kL[t], t >= 2 ? "去找青龙长老问问。" : "继续。");
                return true;
            }
            if (npcName == "青龙长老" && pM3 == 2)
            {
                static const char* kL[11] = {
                    "长老，长老，白虎护卫的徒弟小白虎失魂了，你知道吗？",
                    "这个嘛……",
                    "事关小白虎的性命，您不会也不告诉我吧？",
                    "具体怎么回事，还的问白虎长老才好啊。",
                    "可是他支支吾吾的不肯多说。",
                    "那是由于他对你了解不深，不相信你的为人和能力吧。灵兽村长期不和外界接触，大家脾气多少有些固执……",
                    "您就帮忙想个法子，让白虎长老他……",
                    "白虎老儿门下的事情，我也不好多管。",
                    "您不会让我坐视小白虎失魂，袖手旁观吧？",
                    "让我想想……北俱芦洲和大唐边境交界的地方有一只恶兽，一直是白虎长老的心头大患，你如此如此……还是不行的话，你去找以为名叫高飞的村民, 这般这般……",
                    "就知道青龙长老最好了，我知道该怎么做啦。",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 10) t = 10;
                *body = Menu(kL[t], t >= 10 ? "去大唐边境铲除千年巨鳄。" : "继续。");
                return true;
            }
            if (npcName == "千年巨鳄" && pM3 == 3)
            {
                *body = Menu("（这头恶兽盘踞在大唐边境，正是白虎长老的心头大患。）",
                             "开战（关闭对话后点击千年巨鳄开战）。");
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 4)
            {
                static const char* kL[9] = {
                    "是谁告诉你千年巨鳄盘踞所在的？小小年纪,怎么敢去惹他！",
                    "既然知道有这么一头恶兽存在，在下自当竭力将其降伏，不能让他继续为祸地方。",
                    "真是年轻人，不知道天高地厚，它的厉害你可晓得，伤到没有？？平安回来就好，平安回来就好。",
                    "托长老洪福，在下侥幸已经将它降伏。",
                    "英雄出少年啊，好孩子，了不起啊！！我那徒孙小白虎长大了要是能有你一半出席，老夫就心满意足了。唉，可惜……",
                    "没错，在下已经好好的教训了他，想必它再也不敢为恶了。",
                    "哎这都是命呀。告诉你也没什么用……徒增伤心而已。",
                    "如何，发现小白虎的魂魄没？",
                    "事情是这样的…前些天小白虎犊子玩耍的时候被妖怪将魂魄摄掳走，藏玉凤巢之中，就变成现在这般模样了。我们虽然也去找过数次，奈何凤巢道路过于复杂，只能作罢。可怜的小白虎……不提也罢。",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 8) t = 8;
                *body = Menu(kL[t], t >= 8 ? "深入凤巢救回小白虎的魂魄。" : "继续。");
                return true;
            }
            if (npcName == "无名小妖" && pM3 == 5)
            {
                static const char* kL[2] = {
                    "大胆小妖，可让我逮到你了，快将小白虎的魂魄交出来，还可绕你一死！",
                    "嘿，嘿嘿。要拿回他的魂魄容易，打过我再说。",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "开战（关闭对话后点击无名小妖开战）。" : "继续。");
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 6)
            {
                static const char* kL[2] = {
                    "在下辛不辱使命，已经找到小白虎的魂魄并将其带回来了。",
                    "真是英雄少年啊，小侠端的好手段，你这可是灵兽村的大恩人，我马上就帮这孩子施法换魂，麻烦你先去告诉嬷嬷一声，免得她继续伤心。",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "去告诉嬷嬷好消息。" : "继续。");
                return true;
            }
            if (npcName == "嬷嬷" && pM3 == 7)
            {
                static const char* kL[2] = {
                    "嬷嬷,别伤心啦，小白虎的魂魄我已经找回来了，白虎长老正在为他施法还魂呢，等一会您就能见到活蹦乱跳的小白虎了。",
                    "啊！！！真的？？？这实在是太感谢你了，没有了他，我都不知道怎么活哇！恩人，这有一颗“灵兽蛋”，是老太婆的一点心意，请收下吧，千万不要嫌弃呀！",
                };
                int t = Talk(rid, kQ15Mount3); if (t < 0) t = 0; if (t > 1) t = 1;
                *body = Menu(kL[t], t >= 1 ? "收下灵兽蛋。" : "继续。");
                return true;
            }
        }
    }

    // 坐骑四「锲而不舍」——固定 NPC：白虎长老 1371 / 无名小妖 1192 / 灵兽朱雀(朱雀长老) 1377 /
    //   洛阳五人（胡大力·何小姐·满堂春 1236、小香玉 1253、雷小二 1236 补刷）/
    //   太上老君 1113 / 狐狸贝贝 1006 / 玄奘 1043
    {
        const int pM4 = Progress(rid, kQ15Mount4);
        if (pM4 >= 0 && pM4 <= 12)
        {
            const bool isZhuQue = (npcName == "朱雀长老" || npcName == "灵兽朱雀");
            const bool isLuoYang = IsMount4LuoYang(npcName);
            // 出手顺序：白虎(台词1-3) → 无名小妖(4-7 开战) → 白虎(8-9) → 朱雀(10-14) →
            //          洛阳五人(15 开战) → 朱雀(17-19) → 太上老君(20-25) → 狐狸贝贝(战) →
            //          洛阳五人(27 开战) → 朱雀(29-31) → 玄奘(32-36 战) → 洛阳五人(38 开战) → 朱雀(39-40)
            if (npcName == "白虎长老" && pM4 == 0)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kM4[t], t >= 2 ? "去凤巢七层抓无名小妖。" : "继续。");
                return true;
            }
            if (npcName == "无名小妖" && pM4 == 1)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 3) t = 3; if (t > 6) t = 6;
                *body = Menu(kM4[t], t >= 6 ? "开战（关闭对话后点击无名小妖开战）。" : "继续。");
                return true;
            }
            if (npcName == "白虎长老" && pM4 == 2)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 7) t = 7; if (t > 8) t = 8;
                *body = Menu(kM4[t], t >= 8 ? "去找朱雀长老问出幕后主使。" : "继续。");
                return true;
            }
            if (isZhuQue && pM4 == 3)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 9) t = 9; if (t > 13) t = 13;
                *body = Menu(kM4[t], t >= 13 ? "去洛阳城除掉黑风老妖。" : "继续。");
                return true;
            }
            if (isLuoYang && pM4 == 4)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 14) t = 14; if (t > 14) t = 14;
                *body = Menu(kM4[t], "开战（关闭对话后点击此开战）。");
                return true;
            }
            if (isZhuQue && pM4 == 5)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 16) t = 16; if (t > 18) t = 18;
                *body = Menu(kM4[t], t >= 18 ? "去老君丹房借天罗。" : "继续。");
                return true;
            }
            if (npcName == "太上老君" && pM4 == 6)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 19) t = 19; if (t > 24) t = 24;
                *body = Menu(kM4[t], t >= 24 ? "去大雁塔三层找狐狸贝贝拿天罗。" : "继续。");
                return true;
            }
            if (npcName == "狐狸贝贝" && pM4 == 7)
            {
                *body = Menu("（狐狸贝贝就在眼前，天罗在她身上——ALT+A 攻击她夺回天罗。）",
                             "开战（关闭对话后点击狐狸贝贝开战）。");
                return true;
            }
            if (isLuoYang && pM4 == 8)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 26) t = 26; if (t > 26) t = 26;
                *body = Menu(kM4[t], "开战（关闭对话后点击此开战）。");
                return true;
            }
            if (isZhuQue && pM4 == 9)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 28) t = 28; if (t > 30) t = 30;
                *body = Menu(kM4[t], t >= 30 ? "去玄空僧房找玄奘借地网。" : "继续。");
                return true;
            }
            if (npcName == "玄奘" && pM4 == 10)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 31) t = 31; if (t > 35) t = 35;
                *body = Menu(kM4[t], t >= 35 ? "接受考验（关闭对话后点击玄奘开战）。" : "继续。");
                return true;
            }
            if (isLuoYang && pM4 == 11)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 37) t = 37; if (t > 37) t = 37;
                *body = Menu(kM4[t], "开战（关闭对话后点击此开战）。");
                return true;
            }
            if (isZhuQue && pM4 == 12)
            {
                int t = Talk(rid, kQ15Mount4); if (t < 38) t = 38; if (t > 39) t = 39;
                *body = Menu(kM4[t], t >= 39 ? "收下灵兽蛋。" : "继续。");
                return true;
            }
        }
    }

    // 坐骑五「才智双全」——NPC 全是地图固定 NPC（玄武长老/五虎 1372、幽冥地鬼 1174、镇元大仙 1147、
    //   王母娘娘 1112、桃花仙 1217、东海龙王 1117、马面 1128、绝地魔 1127、黄火牛 1236），
    //   只有「财神」（lua 详情里的 001238|26|9）与「花苗」不在 NPC 表里，由 PendingTargets 补刷。
    //   台词/进度严格照 lua task\坐骑剧情\坐骑5_才智双全.lua 与 坐骑5_XX神珠.lua。
    {
        const int pM5 = Progress(rid, kQ15Mount5);
        if (pM5 >= 0 && pM5 <= 3)
        {
            if (npcName == "玄武长老")
            {
                if (pM5 == 0)
                {
                    int t = Talk(rid, kQ15Mount5); if (t < 0) t = 0; if (t > 6) t = 6;
                    *body = Menu(kM5[t], t >= 6 ? "去找五虎打听五行神珠的下落。" : "继续。");
                    return true;
                }
                if (pM5 == 1)
                {
                    if (!M5HasAllPearls(rid))
                    {
                        *body = Menu("#Y五行神珠还没找齐呢。\n#G金铭（财神）·巨木（镇元大仙）·沧海（东海龙王）·烈焰（黄火牛）·混沌（马面）",
                                     "我再去打听打听。");
                        return true;
                    }
                    int t = Talk(rid, kQ15Mount5); if (t < 7) t = 7; if (t > 17) t = 17;
                    *body = Menu(kM5[t], t >= 17 ? "去和五虎聊聊。" : "继续。");
                    return true;
                }
                if (pM5 == 3)
                {
                    int t = Talk(rid, kQ15Mount5); if (t < 26) t = 26; if (t > 32) t = 32;
                    *body = Menu(kM5[t], t >= 32 ? "收下灵兽蛋。" : "继续。");
                    return true;
                }
            }
            // 五虎：固定一句线索（21~25），交珠走菜单（lua 原为 ALT+G 给予）
            const int ti = M5TigerIdx(npcName);
            if (ti >= 0 && pM5 == 2)
            {
                std::string b = kM5TigerLine[ti];
                if (M5TigerGiven(rid, ti))
                    b += std::string("\n#G（已经收下") + kM5Accept[ti] + "）";
                else
                    b += "\n#Y（五虎每人只认一颗——把珠子交给他试试。）";
                b += "\nmenu\n";
                for (int j = 0; j < 5; ++j)
                    b += std::to_string(j + 1) + "|交出" + kM5Pearls[j] + "\n";
                b += "99|先聊到这儿。";
                *body = b;
                return true;
            }
        }
    }

    // 坐骑五子任务：金铭神珠（财神 → 幽冥地鬼）
    {
        const int qG = Progress(rid, M5QGold);
        if (qG >= 0 && qG <= 1)
        {
            if (npcName == "财神" && qG == 0)
            {
                int t = Talk(rid, M5QGold); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kM5Gold[t], t >= 6 ? "去找幽冥地鬼要回金铭神珠。" : "继续。");
                return true;
            }
            if (npcName == "幽冥地鬼" && qG == 1)
            {
                int t = Talk(rid, M5QGold);
                if (t < 8) t = 8;
                if (t >= 10) t = 9;   // lua: 对话进度 >= 10 时回到 9
                if (t == 8)
                {
                    *body = Menu(kM5Gold[7], "继续。");
                    return true;
                }
                *body = std::string("#Y") + kM5Gold[9] +
                        "\nmenu\n1|其实，强盗这份很有前途的职业我也会做。打劫！\n"
                        "2|区区一百万两银子，拿去便是。\n99|我再想想。";
                return true;
            }
        }
    }
    // 巨木神珠（镇元大仙 → 王母娘娘 → 桃花仙 → 种花苗）
    {
        const int qW = Progress(rid, M5QWood);
        if (qW >= 0 && qW <= 5)
        {
            if (npcName == "镇元大仙" && qW == 0)
            {
                int t = Talk(rid, M5QWood); if (t < 0) t = 0; if (t > 6) t = 6;
                *body = Menu(kM5Wood[t], t >= 6 ? "去蟠桃园找王母娘娘。" : "继续。");
                return true;
            }
            if (npcName == "王母娘娘" && qW == 1)
            {
                int t = Talk(rid, M5QWood); if (t < 7) t = 7; if (t > 10) t = 10;
                *body = Menu(kM5Wood[t], t >= 10 ? "去蟠桃园后找桃花仙。" : "继续。");
                return true;
            }
            if (npcName == "桃花仙" && qW == 2)
            {
                int t = Talk(rid, M5QWood); if (t < 11) t = 11; if (t > 16) t = 16;
                *body = Menu(kM5Wood[t], t >= 16 ? "去照顾旁边的花苗。" : "继续。");
                return true;
            }
            if (npcName == "桃花仙" && qW == 4)
            {
                *body = Menu("#R花苗枯萎了……\n" + std::string(kM5Wood[11]), "再要一株花苗。");
                return true;
            }
            if (npcName == "桃花仙" && qW == 5)
            {
                *body = Menu(kM5Wood[17], "收下巨木神珠。");
                return true;
            }
            if (npcName == "花苗" && qW == 3)
            {
                const int st = GetNum(rid, M5QWood, "花苗状态");   // 1浇水 2施肥 3除虫
                if (st <= 0)
                {
                    *body = Menu("花苗安静地呆在那里，看起来暂时不需要照顾。", "走开。");
                    return true;
                }
                // lua 任务更新：60 秒不照顾 → 进度 4（失败）
                const long long t0 = (long long)GetNum(rid, M5QWood, "花苗时间");
                if (!std::getenv("GDXY2_M5FAST") && t0 > 0 && NowSec() - t0 > 60)
                {
                    SetProgress(rid, M5QWood, 4);
                    SetNum(rid, M5QWood, "花苗状态", 0);
                    SetNum(rid, M5QWood, "花苗时间", 0);
                    *body = Menu("#R由于你没有很好的照顾花苗，花苗枯萎了。\n去找桃花仙再要一株。", "知道了。");
                    return true;
                }
                std::string stName = st == 1 ? "浇水" : (st == 2 ? "施肥" : "除虫");
                *body = std::string("#Y你的花苗需要#R") + stName +
                        "#Y，你快去照顾一下。\nmenu\n1|浇水\n2|施肥\n3|除虫";
                return true;
            }
        }
    }
    // 沧海神珠（东海龙王，一路台词到 21 直接得珠）
    {
        const int qS = Progress(rid, M5QSea);
        if (qS == 0 && npcName == "东海龙王")
        {
            int t = Talk(rid, M5QSea); if (t < 0) t = 0; if (t > 20) t = 20;
            *body = Menu(kM5Sea[t], t >= 20 ? "收下沧海神珠。" : "继续。");
            return true;
        }
    }
    // 烈焰神珠（黄火牛 10 万两情报 → 白骨山暗雷赤焰妖）
    {
        const int qF = Progress(rid, M5QFire);
        if (qF >= 0 && qF <= 2)
        {
            if (npcName == "黄火牛" && qF == 0)
            {
                int t = Talk(rid, M5QFire); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(kM5Fire[t], t >= 3 ? "给他100000两银子。" : "继续。");
                return true;
            }
            if (npcName == "黄火牛" && qF == 1)
            {
                *body = std::string("（黄火牛伸手等着你掏钱……）\nmenu\n")
                        + "1|给黄火牛100000两银子。\n99|先不给。";
                return true;
            }
            if (npcName == "黄火牛" && qF == 2)
            {
                *body = Menu(kM5Fire[4], "去白骨山碰碰运气。");
                return true;
            }
        }
    }
    // 混沌神珠（马面 → 绝地魔 开战）
    {
        const int qC = Progress(rid, M5QChaos);
        if (qC >= 0 && qC <= 1)
        {
            if (npcName == "马面" && qC == 0)
            {
                int t = Talk(rid, M5QChaos); if (t < 0) t = 0; if (t > 2) t = 2;
                *body = Menu(kM5Chaos[t], t >= 2 ? "去地狱迷宫2层找绝地魔。" : "继续。");
                return true;
            }
            if (npcName == "绝地魔" && qC == 1)
            {
                int t = Talk(rid, M5QChaos); if (t < 3) t = 3; if (t > 5) t = 5;
                *body = Menu(kM5Chaos[t], t >= 5 ? "开战（关闭对话后点击绝地魔开战）。" : "继续。");
                return true;
            }
        }
    }

    // ==================== 坐骑六「勇往直前」 ====================
    {
        const int pM6 = Progress(rid, kQ15Mount6);
        if (pM6 >= 0 && pM6 <= 7)
        {
            const int sex = (int)role.DBNum("性别");
            // 凤姑娘（长安城）：进度0 台词1-4
            if (npcName == "凤姑娘" && pM6 == 0)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 0) t = 0; if (t > 3) t = 3;
                *body = Menu(M6Line(t + 1, sex), t >= 3 ? "去四圣庄给罗小蚨捎口信。" : "继续。");
                return true;
            }
            // 罗小蚨（四圣庄）：进度1 台词5-15（15 段后开战梦魇1）
            if (npcName == "罗小蚨" && pM6 == 1)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 4) t = 4; if (t > 14) t = 14;
                *body = Menu(M6Line(t + 1, sex),
                             t >= 14 ? "开战（关闭对话后点击罗小蚨开战）。" : "继续。");
                return true;
            }
            // 麒麟村长：进度2 台词16-25
            if (npcName == "麒麟村长" && pM6 == 2)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 15) t = 15; if (t > 24) t = 24;
                *body = Menu(M6Line(t + 1, sex), t >= 24 ? "回去找罗小蚨。" : "继续。");
                return true;
            }
            // 罗小蚨：进度3 台词26-33（33 段后开战梦魇2，须撑过10回合）
            if (npcName == "罗小蚨" && pM6 == 3)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 25) t = 25; if (t > 32) t = 32;
                *body = Menu(M6Line(t + 1, sex),
                             t >= 32 ? "开战（关闭对话后点击罗小蚨开战）。" : "继续。");
                return true;
            }
            // 麒麟村长：进度4 台词35-39
            if (npcName == "麒麟村长" && pM6 == 4)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 34) t = 34; if (t > 38) t = 38;
                *body = Menu(M6Line(t + 1, sex), t >= 38 ? "去长寿村找南极仙翁。" : "继续。");
                return true;
            }
            // 南极仙翁（长寿村）：进度5 台词40-43
            if (npcName == "南极仙翁" && pM6 == 5)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 39) t = 39; if (t > 42) t = 42;
                *body = Menu(M6Line(t + 1, sex), t >= 42 ? "回四圣庄找罗小蚨。" : "继续。");
                return true;
            }
            // 罗小蚨：进度6 台词44-61（61 段后开战梦魇3）
            if (npcName == "罗小蚨" && pM6 == 6)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 43) t = 43; if (t > 60) t = 60;
                *body = Menu(M6Line(t + 1, sex),
                             t >= 60 ? "开战（关闭对话后点击罗小蚨开战）。" : "继续。");
                return true;
            }
            // 麒麟村长：进度7 台词62-65 → 完成
            if (npcName == "麒麟村长" && pM6 == 7)
            {
                int t = Talk(rid, kQ15Mount6); if (t < 61) t = 61; if (t > 64) t = 64;
                *body = Menu(M6Line(t + 1, sex), t >= 64 ? "收下灵兽蛋。" : "继续。");
                return true;
            }
        }
    }

    if (Progress(rid, kQ11Treasure) == 3 && IsNineImmortal(npcName))
    {
        *body = Menu("佛门宝物之事？玉狐仙当年确实在普陀山一带出没，你不妨去普陀山看看。",
                     "多谢指点，我已寻访过仙家了。");
        return true;
    }
    // 空慈方丈在二称「般若多罗密心经」里也有分支（pSutra==0 会抢），十二称优先
    if (Progress(rid, kQ12DuWang) == 4 && npcName == "空慈方丈")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[6] = {
            "阿密陀佛，施主要《度亡经》? ?",
            "对，方丈，这可是救人的大事儿，一卷经文，度亡魂超生，想来方丈不会吝嗇吧。",
            "非也，不是老衲吝啬。这《度亡经》乃我佛如来亲传真经，也因此我佛如来在经文上手书了#R大明天王咒#W。",
            "大明王天咒，难道.....? ?",
            "不错，此经由大明王天镇护，要得此经者，须得先经受大明王天的试炼。",
            "听说大明王天法力.....但为了救人，也顾不得那许多了，姑且试一试吧。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我接受试炼（关闭对话后点击空慈方丈开战）。" : "继续。");
        return true;
    }
    if (QuestStore::HasQuest(rid, kClaim))
    {
        LuaValue d; QuestStore::ReadData(rid, kClaim, &d);
        const int cw = (int)d[U("cw")].AsNum();
        if (IsClaimNpc((int)role.DBNum("种族"), npcName))
        {
            char b[256];
            snprintf(b, sizeof b, "据说，你行走四方做了不少好事，平民们很感激。你愿意现在就获得#Y%s#W的称谓吗？", TitleOf((int)role.DBNum("种族"), cw));
            *body = Menu99(b, "我就是找你来领头衔的啦。");
            return true;
        }
    }

    const int pFly = Progress(rid, kQFly);
    if (pFly == 0 && npcName == "杜老板")
    {
        *body = Menu("该死的强盗，每次来我这里拿药都不付钱。要是你能帮我去教训他一顿的话我一定会报答你的!那些强盗一般经常在#R长安西#w的山路上出现。", "我这就去教训他们。");
        return true;
    }
    if (pFly == 2 && npcName == "杜老板")
    {
        *body = Menu("太好了，这下可出了一口恶气!作为报答，我送你3000两银子!", "回去复命。");
        return true;
    }

    const int pGhost = Progress(rid, kQGhost);
    if (pGhost >= 0 && npcName == "袁天罡" && !GinActive(rid))
    {
        if (pGhost == 0)
        {
            int t = Talk(rid, kQGhost);
            if (t == 0)
            {
                *body = Menu("真高兴见到你，新的英雄。我是袁天罡，结界的制造者，守卫长安的人。", "继续。");
                return true;
            }
            *body = Menu("几十年来，我的使命就是吸取天地灵气制造结界保护长安。这几年妖气越来越重……请你帮我去药店买一只#R“八角莲叶”#W回来。", "我去帮你买。");
            return true;
        }
        if (pGhost == 1)
        {
            if (HasItem(rid, "八角莲叶", 1))
                *body = Menu("谢谢你。把八角莲叶交给我吧。", "交出八角莲叶。");
            else
                *body = "去帮#G袁天罡#W买个八角莲叶回来。（药店有售）";
            return true;
        }
        if (pGhost == 2)
        {
            *body = "食婴鬼就在#Y大唐境内#W的一个洞窟里，看来是时候清除他了！(ALT+A攻击食婴鬼)";
            return true;
        }
        if (pGhost == 3)
        {
            int t = Talk(rid, kQGhost);
            if (t == 0) { *body = Menu("你做到了!我代长安所有的孩子们谢谢你!……这一切都是因为一只叫做#R“孙悟空”#W的猴子。", "继续。"); return true; }
            if (t == 1) { *body = Menu("孙悟空不肯送取经人上西天，还大闹天宫打碎了琉璃盏，三界结界被彻底破坏。", "继续。"); return true; }
            *body = Menu("孙悟空居然是这种人?哇，我的偶像破灭了。", "结束对话。");
            return true;
        }
    }

    const int pHand = Progress(rid, kQHand);
    if (pHand >= 0 && npcName == "程夫人")
    {
        if (pHand == 0)
        {
            int t = Talk(rid, kQHand);
            if (t == 0) { *body = Menu("我的小宝昨晚上被#R食婴鬼的手下#W抢走了! 你能救救我的孩子吗?", "你放心，我一定帮你伸张正义。"); return true; }
            if (t == 1) { *body = Menu("可怜的母亲！你放心我一定会帮你伸张正义的！", "然后呢？"); return true; }
            *body = Menu("那我就拜托你了，昨晚有人在长安城东看见了食婴鬼的手下！", "好，我这就去杀了他们。");
            return true;
        }
        if (pHand == 1)
        {
            *body = "前往#Y长安城东(172,221)#W找到#G食婴鬼的手下#W并杀了他。（ALT+A食婴鬼的手下）";
            return true;
        }
        if (pHand == 2)
        {
            *body = Menu("谢谢你，你的大恩大德，奴家永世不忘!这点心意就请收下吧。", "收下。");
            return true;
        }
    }

    const int pChild = Progress(rid, kQChild);
    if ((pChild == 0 || pChild == 2) && npcName == "魏征")
    {
        if (pChild == 0)
        {
            int t = Talk(rid, kQChild);
            if (t == 0) { *body = Menu("最近#R长安城#W里走失了不少孩子，你去查访，看看是什么原因。", "我帮你查。"); return true; }
            if (t == 1) { *body = Menu("魏丞相事情多，这样的小事我帮忙也无所谓。", "继续说。"); return true; }
            *body = Menu("那劳驾了，长安城里的#G高统领#W见多识广，你可以先找他谈谈。", "我这就去。");
            return true;
        }
        if (pChild == 2)
        {
            *body = Menu("谢谢你帮这个忙。这个你拿去吧，听说可以用来打造有用的兵器。", "谢谢丞相。");
            return true;
        }
    }
    if (pChild >= 0 && npcName == "高统领" && pChild == 1)
    {
        int t = Talk(rid, kQChild);
        if (t == 0) { *body = Menu("小孩消失？我估计一定是妖魔作祟。", "什么妖魔？"); return true; }
        if (t == 1) { *body = Menu("什么妖魔？长安还有妖魔？", "是的。"); return true; }
        if (t == 2) { *body = Menu("最近妖魔侵袭，听说城外有个叫做#R食婴鬼#w的大魔头，专门吃小孩，定是他干的!", "原来是这样。"); return true; }
        if (t == 3) { *body = Menu("原来是这样~~我去告诉魏丞相去。", "嗯，要提醒大家小心。"); return true; }
        *body = Menu("嗯嗯，要提醒大家都小心啊，外出要结伴而行#110", "我回去复命。");
        return true;
    }

    // ---------------- 二称：定魂珠 ----------------
    const int pSoul = Progress(rid, kQ2Soul);
    if (pSoul >= 0 && npcName == "魏征")
    {
        if (pSoul == 0)
        {
            int t = Talk(rid, kQ2Soul);
            if (t == 0) { *body = Menu("我不知道该不该告诉你这个糟糕的消息……泾河龙王怀恨在心，太宗皇帝受了惊吓，三魂四魄离开元身四处飘散。只有地府#G初江王#W的#R定魂珠#W才能镇住魂魄！", "去地府找初江王要就行了？"); return true; }
            if (t == 1) { *body = Menu("不，初江王的宝物只有打败他的人才能获得。", "初江王的宝物只有打败他才行？"); return true; }
            if (t == 2) { *body = Menu("初江王的宝物只有打败他的人才能获得。", "哈，小case，我这就去打败他。"); return true; }
            *body = Menu("哈，小case，我这就去打败他。", "我这就去地府。");
            return true;
        }
        if (pSoul == 1)
        {
            *body = "要获得定魂珠必须去地府阎王殿找#G初江王#W单挑。#G(ALT+A攻击初江王)";
            return true;
        }
        if (pSoul == 2)
        {
            *body = Menu("你总是那么可靠，下次有麻烦的时候我还会再拜托你的。最近有人送了我一双神行靴作为报答就送你吧。", "收下神行靴。");
            return true;
        }
    }

    // ---------------- 二称：水陆大会 ----------------
    const int pWater = Progress(rid, kQ2Water);
    if (pWater == 0 && npcName == "袁天罡" && !GinActive(rid))
    {
        int t = Talk(rid, kQ2Water);
        static const char* kLine[5] = {
            "我听说地狱的十王降魔阵已被孙悟空和白骨仙联手夹攻破坏……如今之计，只有开一个宣扬佛法的水陆大会，超度天下亡灵。",
            "不是说世人都诵小乘佛法吗？",
            "小乘佛法只能度己，不能度人。整个长安，天下间懂得大乘佛法只有一个人，除了他以外，没有其他人有资格担当水陆大会主持一职!",
            "那这个人是谁呢？",
            "天机不可泄露，如果你是有心人，你一定找得到。",
        };
        if (t < 0) t = 0;
        if (t > 4) { *body = Menu(kLine[4], "我这就去找。"); return true; }
        *body = Menu(kLine[t], t == 4 ? "我这就去找。" : "继续。");
        return true;
    }
    if (pWater == 1 && npcName == "玄奘")
    {
        *body = Menu("担当水陆大会的主持一职?很遗憾，贫僧并不想去做这件事……真正的大乘佛法在西天，我佛如来有经三藏，只有这三藏真经，才能真正化解天下的仇恨。", "原来玄奘法师也是浪得虚名啊!这就告辞。");
        return true;
    }
    if (pWater == 2 && npcName == "袁天罡" && !GinActive(rid))
    {
        *body = Menu("袁大师，玄奘法师说没有三藏真经他也不会大乘佛法，你开水陆大会还是另请高明吧。", "复命。");
        return true;
    }

    // ---------------- 二称：般若多罗密心经 ----------------
    const int pSutra = Progress(rid, kQ2Sutra);
    if (pSutra == 0 && npcName == "空慈方丈")
    {
        int t = Talk(rid, kQ2Sutra);
        static const char* kLine[6] = {
            "大事不好!昨夜老衲夜观星象，东方紫薇星一带妖气大起……难道地狱里的十王降魔阵已经被破了？？",
            "老方丈，什么是十王降魔阵？",
            "十王降魔阵，乃十殿阎王用自己几万年的功力结合起来，搭上性命结成的一个大阵……封印的正是白骨仙。",
            "那么怎么知道这个“十王降魔阵”有没有被打破？",
            "那只有去地狱看看，才能知道究竟发生了什么事情了。",
            "据说在长安外有一神秘地方叫#G阴阳洞#W的可以互通阴阳界。掌管这个封印的听说是#R秦广王。",
        };
        if (t < 0) t = 0;
        if (t > 5) { *body = Menu(kLine[5], "我这就去地狱。"); return true; }
        *body = Menu(kLine[t], t == 5 ? "我这就去地狱。" : "继续。");
        return true;
    }
    if (pSutra == 1 && npcName == "秦广王")
    {
        int t = Talk(rid, kQ2Sutra);
        static const char* kLine[4] = {
            "一万三千年来，孙悟空一直想从地狱深处把白骨仙救出去……如今十王降魔阵受到重大伤害，六成功力都被打飞了。",
            "孙悟宝? ! !齐天大圣孙悟空? 要怎么对付他?",
            "唯今之计，只有用金山寺的密宝#R“般若多罗密心经”#W为十王降魔阵做加持，才能压住白骨仙的妖力。",
            "你从阳界来必是知道#R金山寺#W在那长安西之僻静之处，我就不多言了，请你速去速回吧。",
        };
        if (t < 0) t = 0;
        if (t > 3) { *body = Menu(kLine[3], "我这就去金山寺。"); return true; }
        *body = Menu(kLine[t], t == 3 ? "我这就去金山寺。" : "继续。");
        return true;
    }
    if (pSutra == 2 && npcName == "晦明禅师")
    {
        int t = Talk(rid, kQ2Sutra);
        static const char* kLine[3] = {
            "你要般若多罗密心经做加持?我也很想给你。但前几天有一只#R黑熊精#W来寺里捣乱，把心经给抢走了。",
            "哇~不是这么巧吧?妖怪们的消息这么灵通啊?",
            "这只妖怪据说还在外面四处游荡，老衲年老无力拿回，既然你有用，就请你自己去拿吧。",
        };
        if (t < 0) t = 0;
        if (t > 2) { *body = Menu(kLine[2], "OK，我这就去。"); return true; }
        *body = Menu(kLine[t], t == 2 ? "OK，我这就去。" : "继续。");
        return true;
    }
    if (pSutra == 3 && npcName == "秦广王")
    {
        *body = "去寺外找只#G黑熊精#W，打败他拿到般若多罗密心经。#G(ALT+A攻击黑熊精)";
        return true;
    }
    if (pSutra == 4 && npcName == "秦广王")
    {
        if (HasItem(rid, "般若多罗密心经", 1))
            *body = Menu("太遗憾了,你来晚了……", "交出般若多罗密心经。");
        else
            *body = "速去将般若多罗密心经带给#G秦广王。#G(请将般若多罗密心经交给秦广王)";
        return true;
    }

    // ---------------- 三称：春三十娘 ----------------
    const int pSpring = Progress(rid, kQ3Spring);
    if (pSpring == 0 && npcName == "至尊小宝")
    {
        int t = Talk(rid, kQ3Spring);
        static const char* kLine[3] = {
            "该死该死该死，该死的春三十娘，还自称什么“桃花过处，寸草不生，金钱落地，人头不保”! !结果中了她的八伤拳。",
            "你就是斧头帮帮主?难怪长了一付斗鸡眼。",
            "谁说我斗鸡眼?我只是把视线集中在一点，改变我对以往事物的看法而已~",
        };
        if (t < 0) t = 0;
        if (t > 2) { *body = Menu(kLine[2], "说吧，找我什么事。"); return true; }
        *body = Menu(kLine[t], t == 2 ? "说吧，找我什么事。" : "继续。");
        return true;
    }
    if (pSpring == 1 && npcName == "春三十娘")
    {
        int t = Talk(rid, kQ3Spring);
        static const char* kLine[4] = {
            "你是来为斧头帮报仇的?我告诉你，别傻了,那是他在利用你。他其实是#R孙悟空转世#W！",
            "什么，孙悟空转生? (哇，真的假的啊? )",
            "没错的，孙悟空把白骨仙从十王降魔阵里救了出来……这个秘密既然你知道了，那么你就死定了!",
            "啊~~我好怕怕啊~~~",
        };
        if (t < 0) t = 0;
        if (t > 3) { *body = Menu(kLine[3], "那就动手吧。"); return true; }
        *body = Menu(kLine[t], t == 3 ? "那就动手吧。" : "继续。");
        return true;
    }
    if (pSpring == 2 && npcName == "至尊小宝")
    {
        const int t = Talk(rid, kQ3Spring);
        if (t == 0) { *body = Menu("什么?你说我是孙猴子转世?你认错人了吧?哈哈哈，开玩笑，我怎么可能是那只猴子呢!", "看你嚣张的样子和斗鸡眼，真想海扁你!"); return true; }
        *body = Menu("英雄你放过我吧。我不是猴子，我要跟晶晶姑娘结婚!", "走吧。");
        return true;
    }

    // ---------------- 三称：山贼之灵 ----------------
    const int pBandit = Progress(rid, kQ3Bandit);
    if (pBandit == 0 && npcName == "二当家")
    {
        const int t = Talk(rid, kQ3Bandit);
        if (t == 0) { *body = Menu("什么你说你想要加入斧头帮，想当一个好山贼?……首先就要接受入门级的考验，去#R大雁塔六层#W干掉#R山贼之灵#W。", "有没有搞错啊~不去行不行啊。"); return true; }
        *body = Menu("有没有搞错啊~不去行不行啊，又是这么老套的任务。", "好吧，我去。");
        return true;
    }
    if (pBandit == 2 && npcName == "二当家")
    {
        *body = Menu("哇，你真的能打败山贼之灵?厉害厉害……好，从现在开始，你就是我斧头帮的一员了。", "加入斧头帮。");
        return true;
    }

    // ---------------- 三称：夜光珠 ----------------
    const int pPearl = Progress(rid, kQ3Pearl);
    if (pPearl == 0 && npcName == "晶晶姑娘")
    {
        const int t = Talk(rid, kQ3Pearl);
        if (t == 0) { *body = Menu("长夜漫漫，无心睡眠……这里有一个专偷人宝物的妖怪小偷，名字叫做伶俐鬼，我的夜光珠也被她盗走了。你能帮我夺回来吗?", "晶晶姑娘如此美丽，还有人敢偷你的东西呀?"); return true; }
        *body = Menu("她偷了我的夜光珠以后就逃走了，现在似乎藏匿在江州一带。", "我去帮你拿回来。");
        return true;
    }
    if (pPearl == 1 && npcName == "晶晶姑娘")
    {
        *body = "去江洲城#Y大唐境内(619,157)#W找偷东西的#G伶俐鬼#W。#G（ALT+A攻击伶俐鬼）";
        return true;
    }
    if (pPearl == 2 && npcName == "晶晶姑娘")
    {
        int t = Talk(rid, kQ3Pearl);
        static const char* kLine[3] = {
            "啊，真的是夜光珠。本来我没抱太多希望了呢，没想到你真的做到了!太谢谢你！",
            "小意思， 不就是一个小鬼嘛， 举手之劳啦~",
            "这颗夜光珠，我本来是准备送给斧头帮帮主的……你能帮我把这夜光珠交给帮主吗?",
        };
        if (t < 0) t = 0;
        if (t > 2) { *body = Menu(kLine[2], "我帮你送。"); return true; }
        *body = Menu(kLine[t], t == 2 ? "我帮你送。" : "继续。");
        return true;
    }
    if (pPearl == 3 && npcName == "至尊小宝")
    {
        if (HasItem(rid, "夜光珠", 1))
            *body = Menu("什么?这是晶晶姑娘送给我的?……我决定和她结婚! ! !这些钱给你买酒喝。", "交出夜光珠。");
        else
            *body = "夜光珠交给#G斧头帮帮主#W。#Y(斧头帮帮主是至尊小宝)";
        return true;
    }

    // ---------------- 三称：羊脂仙露 ----------------
    const int pDew = Progress(rid, kQ3Dew);
    if (pDew == 0 && npcName == "三当家")
    {
        const int t = Talk(rid, kQ3Dew);
        if (t == 0) { *body = Menu("前些天，一个外号桃花杀手的女人路过我们帮……我们帮主就中了那个女人的八~~~伤~~~~~~~~~拳!", "(这个疯子~乱七糟说的一堆废话〉中了这个伤以后会怎么样?"); return true; }
        *body = Menu("中了这个伤以后会怎么样?", "我去找羊脂仙露。");
        return true;
    }
    if (pDew == 1 && npcName == "三当家")
    {
        if (HasItem(rid, "羊脂仙露", 1))
            *body = Menu("给他羊脂仙露救他们帮主。#G（将羊脂仙露交给三当家）", "交出羊脂仙露。");
        else
            *body = "给他羊脂仙露救他们帮主。#G（将羊脂仙露交给三当家）";
        return true;
    }
    // ---------------- 四称：加入天兵 ----------------
    const int pArmy = Progress(rid, kQ4Army);
    if (pArmy == 0 && npcName == "玉皇大帝" && !QuestStore::HasQuest(rid, kQ9Wukong))
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("那个忤逆的孙猴子，终于把白骨仙从地狱里给救了出来……你既然身负绝技，为什么不加入我们正义的军队?", "参加天军?能做一个天兵，将来也是个不错的回忆啊。"); return true; }
        if (t == 1) { *body = Menu("李天王的十万天军是最后的希望，为了三界的存亡而尽力吧!", "好，我加入天军。"); return true; }
        *body = Menu("既如此，你先去找托塔李天王李靖吧。", "去找李靖。");
        return true;
    }
    if (pArmy == 1 && npcName == "李靖")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("你要加入天军?那要看看你有没有足够的实力!", "如何证明?"); return true; }
        *body = Menu("去#R哪吒三太子#W和#G二郎真君#W那里看看，他们会考你。不通过他们的考验，我是不会让你加入天军的。", "去接受考验。");
        return true;
    }
    if (pArmy == 2 && npcName == "哪吒" && GetNum(rid, kQ4Army, "哪吒") == 0)
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("既然父王让你来的，好吧，如果你能打败我手下的亲卫兵，我就承认你的实力。", "就是打胜你的亲兵那么简单啊?"); return true; }
        if (t == 1) { *body = Menu("不过就算你胜了也不要太得意，我只是一半的保证，另外的你要找二郎神君。", "动手吧。"); return true; }
        *body = Menu("准备好了就点我开战。", "开战。");
        return true;
    }
    if (pArmy == 2 && npcName == "二郎神" && GetNum(rid, kQ4Army, "杨戬") == 0)
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("既然大帅让你来的，好吧，如果你能打败我手下的亲卫兵，我就承认你的实力。", "也是打胜你的亲兵那么简单啊?"); return true; }
        if (t == 1) { *body = Menu("也别太大意，小心了。", "动手吧。"); return true; }
        *body = Menu("准备好了就点我开战。", "开战。");
        return true;
    }
    if (pArmy == 3 && npcName == "李靖")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("恩，你已经通过了三太子和二郎真君的考验，这说明你确实有一定的实力。孙悟空白骨山正要与牛魔王连手，你就先作为前锋，去刺探一下#R魔王寨牛魔王#W的虚实吧!", "属下领命!"); return true; }
        *body = Menu("牛魔王乃万魔之首，实力非同小可，你应多加小心。", "去魔王寨。");
        return true;
    }
    if (pArmy == 4 && npcName == "牛魔王")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("看你挺面生的不像是我老牛家的人。", "啊?是吗?大王你是贵人多忘事吧?"); return true; }
        if (t == 1) { *body = Menu("不对，最近听说天庭下来了个探子，我看你问题不小!!", "不好！这魔头真是精明！"); return true; }
        *body = Menu("既然被我看穿，那就留下命来!", "动手吧。");
        return true;
    }
    if (pArmy == 5 && npcName == "玉皇大帝")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { *body = Menu("白骨仙是天生的怪胎……天庭历称发生这场惨烈战斗的日子为“众神末日”。", "既然如此，一切不都了结了吗?怎么现在又发生了那么多事情呢?"); return true; }
        if (t == 1) { *body = Menu("可是那孙猴子不听教诲，反下天宫，居然把白骨仙从十王降魔阵里救了出来……你下界有功，去#R找托塔李天王#W吧。", "去找李靖。"); return true; }
        *body = Menu("去找李靖领赏吧。", "去找李靖。");
        return true;
    }
    if (pArmy == 6 && npcName == "李靖")
    {
        *body = Menu("嗯，不错，不错，天庭有了你这样的奇才，真是福气啊。现在我决定嘉封你为:雷霆天兵。", "领赏。");
        return true;
    }

    // ---------------- 四称：四琉璃碎片 ----------------
    const int pShard = Progress(rid, kQ4Shard);
    if (pShard == 0 && npcName == "王母娘娘")
    {
        int t = Talk(rid, kQ4Shard);
        static const char* kLine[6] = {
            "我无法向你表达我心中的愤怒……可恨的孙悟空……他居然打碎了我最珍爱的琉璃盏!!",
            "这个事情我早就知道了，如今有没有挽回的可能呢？",
            "琉璃盏碎成了四块……落到了人间，我希望有人能帮我找回来。",
            "我可以去帮你找啊，不过你知道掉哪里了吗?",
            "据千里眼的观察回报，一块落在了长安#R袁天罡#W的手上，一块被长寿村#R天寿老人#W得到，一块在地狱的#G转轮王#W那里，还有一块……似乎是在流沙河……",
            "收到~我这就去帮你拿回来。",
        };
        if (t < 0) t = 0;
        if (t >= 5) { *body = Menu(kLine[5], "我这就去帮你拿回来。"); return true; }
        *body = Menu(kLine[t], "继续。");
        return true;
    }
    if (pShard == 1 && npcName == "袁天罡" && GetNum(rid, kQ4Shard, "袁") == 0 && !GinActive(rid))
    {
        *body = Menu("琉璃盏的碎片确实有一块在我手上……你打败食婴鬼、勇闯地狱十王降魔阵，这些事迹我都知道，这块碎片你拿去吧。", "收下碎片。");
        return true;
    }
    if (pShard == 1 && npcName == "转轮王" && GetNum(rid, kQ4Shard, "转轮") == 0)
    {
        *body = Menu("琉璃盏的碎片?那个无聊的东西啊，我差点就丢掉了，既然你要就给你吧。", "收下碎片。");
        return true;
    }
    if (pShard == 1 && npcName == "天寿老人" && GetNum(rid, kQ4Shard, "天寿") < 3)
    {
        *body = Menu("琉璃盏的碎片?这可是孙猴子大闹天宫才流落人间的宝物……拿#R2000#W两银子来吧。", "给2000两。");
        return true;
    }
    if (pShard == 1 && npcName == "沙和尚" && GetNum(rid, kQ4Shard, "沙僧") == 0)
    {
        *body = Menu("你想要琉璃盏的碎片?妖怪我最佩服的就是有能力的人了，赢了我手中的铲先。", "动手吧。");
        return true;
    }
    if (pShard == 2 && npcName == "王母娘娘")
    {
        if (HasItem(rid, "琉璃盏碎片", 4))
            *body = Menu("你已经找到了4片琉璃盏，快交给我吧。", "交出4片琉璃盏。");
        else
            *body = "你已经找到了4片琉璃盏，快去找#G王母娘娘#W吧。";
        return true;
    }

    // ---------------- 四称：摄魂鬼 ----------------
    const int pSoul4 = Progress(rid, kQ4Soul);
    if (pSoul4 == 0 && npcName == "幸存者")
    {
        int t = Talk(rid, kQ4Soul);
        if (t == 0) { *body = Menu("最近村子里来了个凶猛的妖怪，专门吸人的灵魂……那个妖怪每天都会来吸食人的灵魂。", "如此猖獗的妖怪?告诉我他在哪里?"); return true; }
        if (t == 1) { *body = Menu("我只知道他叫#R摄魂鬼#W，住在一个#R边境南的山洞里#W，饿了就到这一带游荡，吸人魂魄。", "我替你们除害去。"); return true; }
        *body = "去#Y大唐边境（506.33）#W的山洞里解决#G摄魂鬼#W。";
        return true;
    }
    if (pSoul4 == 1 && npcName == "摄魂鬼")
    {
        *body = Menu("去#Y大唐边境（506.33）#W的山洞里解决#G摄魂鬼#W。#G（对摄魂鬼ALT+A进行攻击）", "动手吧。");
        return true;
    }
    if (pSoul4 == 2 && npcName == "幸存者")
    {
        *body = Menu("你暂时制服了摄魂鬼……救命之恩，无以回报，我这有个宝贝你拿去看看有没有用吧。", "收下宝贝。");
        return true;
    }

    // ---------------- 四称：滋扰高小姐的妖怪 ----------------
    const int pPig = Progress(rid, kQ4Pig);
    if (pPig == 0 && npcName == "高老先生")
    {
        int t = Talk(rid, kQ4Pig);
        if (t == 0) { *body = Menu("糟了糟了，我的女儿被妖怪盯上了……还说三天以后就要来迎娶我的女儿，这可怎么办啊！", "老丈你女儿被什么妖怪盯上了？"); return true; }
        if (t == 1) { *body = Menu("这个我女儿比我清楚，你可以去问她。我知道你是能人异士，求你救救我的女儿吧！", "好的，我了解一下情况先~"); return true; }
        *body = Menu("求你救救我的女儿吧！", "去找高小姐。");
        return true;
    }
    if (pPig == 1 && npcName == "高小姐")
    {
        *body = Menu("那只妖怪整天变换形象，有时候是个猪脸，有时候又是个将军的样子……他说三天以后就要来娶我，你能帮我吗？", "我这就去解决那妖怪！");
        return true;
    }
    if (pPig == 2 && npcName == "猪八戒")
    {
        int t = Talk(rid, kQ4Pig);
        if (t == 0) { *body = Menu("毛头猪脸的妖怪，你长得这么丑，还敢强抢民女?", "动手吧。"); return true; }
        *body = Menu("混帐！我是天上的天蓬元帅下凡……先吃你猪爷爷一钉耙！！", "动手吧。");
        return true;
    }
    if (pPig == 3 && npcName == "高老先生")
    {
        *body = Menu("太谢谢你了！我们高家终于不用招一个妖怪女婿了……这5000两银子和一些药材，请您笑纳。", "收下谢礼。");
        return true;
    }
    // ---------------- 五称：天宫名菜 ----------------
    const int pDish = Progress(rid, kQ5Dish);
    if (pDish == 0 && npcName == "雷鸟")
    {
        *body = Menu("大王的婚事在即，如果能有#R“天宫的名菜”#W锦上添花的话，大王一定会非常高兴的!", "我去天宫取菜。");
        return true;
    }
    if (pDish == 1 && npcName == "仙女")
    {
        int t = Talk(rid, kQ5Dish);
        static const char* kLine[4] = {
            "天宫的名菜是嫦娥姐姐亲手烹调的菜式，是三界最美味的，怎么可能轻易给你呢?别痴心妄想了，回去吧。",
            "受人之托，忠人之事，不拿到我是不会走的。",
            "什么?你还不走?真是不到黄河心不死……好吧，我就给你一次机会，如果你能打赢嫦娥姐姐的玉兔的话，我就把“天宫的名菜”给你!",
            "打就打，谁怕谁啊！",
        };
        if (t < 0) t = 0;
        if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "动手吧。" : "继续。");
        return true;
    }
    if (pDish == 2 && npcName == "雷鸟")
    {
        if (HasItem(rid, "天宫的名菜", 1))
            *body = Menu("哇，是天宫名菜也!你真的做到了!……我身上的这个宝贝百炼精铁也请你拿去！", "交出天宫名菜。");
        else
            *body = "将天宫的名菜交给#G雷鸟#W。";
        return true;
    }

    // ---------------- 五称：天宫玉酒 ----------------
    const int pWine = Progress(rid, kQ5Wine);
    if (pWine == 0 && npcName == "牛妖")
    {
        *body = Menu("伤脑筋，真伤脑筋……大王马上就要和青青成婚了，可到现在还没拿的出手的喜酒。", "我去天宫要玉酒。");
        return true;
    }
    if (pWine == 1 && npcName == "王母娘娘")
    {
        int t = Talk(rid, kQ5Wine);
        static const char* kLine[3] = {
            "想要玉酒可没那么容易，最少，得看看我的宠物同不同意，哦呵呵呵!!",
            "什么？还要打仗？",
            "玉酒，玉酒，时隔五百年我又喝上了这玉酒……",
        };
        if (t < 0) t = 0;
        if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "动手吧。" : "继续。");
        return true;
    }
    if (pWine == 2 && npcName == "牛魔王")
    {
        if (HasItem(rid, "天宫玉酒", 1))
            *body = Menu("将玉酒交给牛魔王。", "交出玉酒。");
        else
            *body = "将玉酒交给#G牛魔王#W。";
        return true;
    }

    // ---------------- 五称：找到紫霞 ----------------
    const int pZixia = Progress(rid, kQ5Zixia);
    if (pZixia == 0 && npcName == "紫霞")
    {
        *body = Menu("你就是紫霞？", "和紫霞谈谈孙悟空。");
        return true;
    }
    if (pZixia == 1 && npcName == "绝地魔")
    {
        *body = Menu("到地狱迷宫杀死#G绝地魔#W，把紫青宝剑抢回来。", "动手吧。");
        return true;
    }
    if (pZixia == 2 && npcName == "紫霞")
    {
        if (HasItem(rid, "紫青宝剑", 1))
            *body = Menu("将紫青宝剑交给紫霞。", "交出紫青宝剑。");
        else
            *body = "将紫青宝剑交给#G紫霞#W。";
        return true;
    }
    // ---------------- 六称：孽缘 ----------------
    const int pFate = Progress(rid, kQ6Fate);
    if (pFate == 0 && npcName == "菩提祖师")
    {
        int t = Talk(rid, kQ6Fate);
        static const char* kLine[5] = {
            "哎，自从一万三千年前孙悟空那个孽徒被情欲纠缠，叛出我门下之后，方寸山就整整冷落了一万多年!",
            "这可不妙，那么方寸心法不是要失传了吗?",
            "要是再没有弟子来学，方寸的心法就要失传了!最近听说有些信徒想来学道，可是却不知道为什么，他们还在方寸山游荡。",
            "感谢倒是不必了。有什么好处吗，嘿嘿?",
            "要是你可以让我收上3个以上的门徒，我就告诉你孙悟空和白骨仙之间的因缘纠葛。",
        };
        if (t < 0) t = 0;
        if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "成交。" : "继续。");
        return true;
    }
    if (pFate == 1 && npcName == "道士")
    {
        *body = Menu("是你帮我实现了见一见太上老君的梦想。所以我相信你，我会加入方寸门下好好修行的!", "邀请道士入门。");
        return true;
    }
    if (pFate == 1 && npcName == "游方术士")
    {
        *body = Menu("多谢你帮我找回剃刀!既然你推荐我去方寸山菩提老祖的门下修炼，我决定加入方寸山这个门派了!", "邀请术士入门。");
        return true;
    }
    if (pFate == 1 && npcName == "陈百万")
    {
        *body = Menu("我上山这几年正是为了修仙的，既然你推荐了菩提老祖，我就拜他为师好好修炼吧!", "邀请陈百万入门。");
        return true;
    }
    if (pFate == 2 && npcName == "菩提祖师")
    {
        int t = Talk(rid, kQ6Fate);
        static const char* kLine[6] = {
            "恩，干的不错，这500两银子作为辛苦费你拿去吧。",
            "500两?我们当初说好的不是这样吧?",
            "为什么不要?嫌少?那好吧，再加500两……",
            "喂，菩提老儿，你不要跟我耍花样啊。",
            "你想怎么样?",
            "我们当初说好的，你答应告诉孙悟空和白骨仙之间的真正秘密。",
        };
        if (t < 0) t = 0;
        if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "动手吧。" : "继续。");
        return true;
    }

    // ---------------- 六称：孽缘之太上老君 ----------------
    const int pLaozun = Progress(rid, kQ6Laozun);
    if (pLaozun == 0 && npcName == "道士")
    {
        *body = Menu("我们道家子弟的最高梦想就是见一见道门始祖#R太上老君#W，你能帮我去实现这个理想吗?", "帮你走一趟。");
        return true;
    }
    if (pLaozun == 1 && npcName == "太上老君")
    {
        *body = Menu("快走吧快走吧，我忙着呢，别烦我!", "老道，我只是受人之托来拜访你。");
        return true;
    }
    if (pLaozun == 2 && npcName == "道士")
    {
        *body = Menu("啊，太上老君跟你说话了呢……谢谢你帮我实现了梦想!", "回去复命。");
        return true;
    }

    // ---------------- 六称：孽缘之思情 ----------------
    const int pLove = Progress(rid, kQ6Love);
    if (pLove == 0 && npcName == "陈百万")
    {
        *body = Menu("我是想来山上修道的，不过我在长安还有好大的产业，让人放心不下……我想找个人去问问我在长安的夫人。", "去长安打听。");
        return true;
    }
    if (pLove == 1 && npcName == "陈夫人")
    {
        *body = Menu("陈百万那个死鬼，说什么要去山上修道，一去就是几年不回来……我已经另嫁人啦，他的那几个店铺现在也归了别人。", "回去告诉陈百万。");
        return true;
    }
    if (pLove == 2 && npcName == "陈百万")
    {
        *body = Menu("看来我还是太天真了……我终于懂了，谢谢你!我身上还有最后5万两银子，你拿去吧!", "收下银子。");
        return true;
    }

    // ---------------- 六称：孽缘之海底妖尸 ----------------
    const int pCorpse = Progress(rid, kQ6Corpse);
    if (pCorpse == 0 && npcName == "游方术士")
    {
        int t = Talk(rid, kQ6Corpse);
        static const char* kLine[4] = {
            "唉……唉……唉……",
            "这位老兄，你干嘛唉声叹气?",
            "我不知道该不该告诉你这桩事，但这个麻烦如果不解决的话，我的修行将无法继续下去。",
            "看你是热心人，我就告诉你吧。每个术士身上都会带着剃度的剃刀，我的刀被来自#R海底迷宫三层#W的一只千年#R妖尸#W夺走了。",
        };
        if (t < 0) t = 0;
        if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我去帮你拿回来。" : "继续。");
        return true;
    }
    if (pCorpse == 1 && npcName == "千年妖尸")
    {
        *body = Menu("去海底迷宫三层解决千年妖尸，拿回剃刀。", "动手吧。");
        return true;
    }
    if (pCorpse == 2 && npcName == "游方术士")
    {
        if (HasItem(rid, "剃刀", 1))
            *body = Menu("把剃刀还给游方术士。", "交还剃刀。");
        else
            *body = "把剃刀还给#G游方术士#W。";
        return true;
    }
    // ---------------- 七称：玄天神鞭 ----------------
    const int pWhip = Progress(rid, kQ7Whip);
    if (pWhip == 0 && npcName == "沙铁匠")
    {
        *body = Menu("你知不知道，这世界上有一种叫做#R玄天神鞭#W的宝贝，用它打造出来的装备能够破除仙人的金身。",
                     "还有这么厉害的东东?");
        return true;
    }
    if (pWhip == 1 && npcName == "李靖")
    {
        *body = Menu("玄天神鞭是33层兜率天最大的秘宝……这样吧，#R狮驼岭的多头神魔#W触犯天条，你先去把他解决了再说吧。",
                     "晕，你是利用我当苦力吧?");
        return true;
    }
    if (pWhip == 2 && npcName == "多头神魔")
    {
        *body = Menu("去狮驼岭打败多头神魔。", "动手吧。");
        return true;
    }
    if (pWhip == 3 && npcName == "李靖")
    {
        *body = Menu("干的不错，作为奖励，玄天神鞭就借你一用吧!", "多谢多谢。");
        return true;
    }
    if (pWhip == 4 && npcName == "沙铁匠")
    {
        if (HasItem(rid, "玄天神鞭", 1))
            *body = Menu("把玄天神鞭交给沙铁匠。", "把玄天神鞭给他。");
        else
            *body = "把玄天神鞭交给沙铁匠。";
        return true;
    }

    // ---------------- 七称：拯救唐僧 ----------------
    const int pTang = Progress(rid, kQ7Tang);
    if (pTang == 0 && npcName == "玄空")
    {
        *body = Menu("大师兄#R玄奘#W不知道什么缘故染上了怪病，这几天发了高热，一直昏迷不醒，危在旦夕……",
                     "玄奘可是佛祖钦点的取经人。");
        return true;
    }
    if (pTang == 1 && npcName == "观音姐姐" && !GinActive(rid))
    {
        int t = Talk(rid, kQ7Tang);
        static const char* kLine[6] = {
            "你的来意我已经知道了。玄奘得的并不是病，而是#R因果#W。",
            "什么因果?说来听听?",
            "因为孙悟空带着白骨仙回到了500年前……前世的金蝉子遭遇危机，今生的玄奘才会生命垂危……",
            "那玄奘岂不是没救了?",
            "无论如何，玄奘绝不能死，我会用法力扭转时空回到500年前，在这之前你一定要保住玄奘的性命。",
            "光靠净瓶中的仙露不足以救人。你去#R北俱芦洲#W找#R冰风怪#W和#R翻天鬼#W，取#R绿烟如梦#W和#R龙鳞#W，交给#R龙窟#W的#R天一神将#W融合。",
        };
        if (t < 0) t = 0;
        if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我这就去。" : "继续。");
        return true;
    }
    if (pTang == 2 && (npcName == "翻天鬼" || npcName == "冰风怪"))
    {
        *body = Menu(std::string("打败") + npcName + "，夺取" +
                     (npcName == "翻天鬼" ? "龙鳞。" : "绿烟如梦。"), "动手吧。");
        return true;
    }
    if (pTang == 2 && npcName == "天一神将")
    {
        const bool ok = HasItem(rid, "龙鳞", 1) && HasItem(rid, "绿烟如梦", 1);
        if (ok) *body = Menu("把龙鳞和绿烟如梦交给天一神将，融合进净瓶仙露。", "交给天一神将。");
        else *body = "还需要#R龙鳞#W和#R绿烟如梦#W各一件。";
        return true;
    }
    if (pTang == 3 && (npcName == "玄裝" || npcName == "玄奘"))
    {
        if (HasItem(rid, "仙露", 1)) *body = Menu("把仙露交给玄裝。", "喂他服下仙露。");
        else *body = "把仙露交给玄裝。";
        return true;
    }
    if (pTang == 4 && npcName == "观音姐姐" && !GinActive(rid))
    {
        *body = Menu("恩，在你为仙露奔波的时候，我已经回到500年前收复了孙悟空……", "常世与现世?什么意思?");
        return true;
    }
    // ---------------- 八称：妙法莲华经 ----------------
    const int pSutra8 = Progress(rid, kQ8Sutra);
    if (pSutra8 == 0 && npcName == "紫霞")
    {
        *body = Menu("我想，你一定很奇怪我，孙悟空，小白，我们三个人之间的关系。", "对。到底是怎么回事？");
        return true;
    }
    if (pSutra8 == 1 && npcName == "法明方丈")
    {
        *body = Menu("妙法莲华经被#R龙窟六层的断情蛛#W偷走了，那是只夺天地造化的可怕巨大蜘蛛，我劝你还是算了吧！",
                     "受人之托，忠人之事。");
        return true;
    }
    if (pSutra8 == 2 && npcName == "断情蛛")
    {
        *body = Menu("去龙窟打败断情蛛，夺回妙法莲华经。", "动手吧。");
        return true;
    }
    if (pSutra8 == 3 && npcName == "紫霞")
    {
        if (HasItem(rid, "妙法莲华经", 1))
            *body = Menu("把妙法莲华经交给紫霞。", "交出经书。");
        else
            *body = "把妙法莲华经交给#G紫霞#W。";
        return true;
    }

    // ---------------- 八称：一万三千年之前 ----------------
    const int pPast8 = Progress(rid, kQ8Past);
    if (pPast8 == 0 && npcName == "孙悟空")
    {
        *body = Menu("有意思，像你这样能走到这里来的家伙可不多——看来你一定找我很久了。没错，我就是大闹天宫的齐天大圣!",
                     "哇，你怎么会变成这样?");
        return true;
    }
    if (pPast8 == 1 && (npcName == "天之战神" || npcName == "地之战神" || npcName == "人之战神"))
    {
        const std::string key = npcName == "天之战神" ? "天" : (npcName == "地之战神" ? "地" : "人");
        if (GetNum(rid, kQ8Past, key.c_str()) == 0)
            *body = Menu(std::string("击败") + npcName + "。", "动手吧。");
        else
            *body = std::string("#G") + npcName + "已经被击败。";
        return true;
    }
    if (pPast8 == 1 && npcName == "小白")
    {
        const bool all = GetNum(rid, kQ8Past, "天") == 1 && GetNum(rid, kQ8Past, "地") == 1 &&
                         GetNum(rid, kQ8Past, "人") == 1;
        if (all)
            *body = Menu("真了不起，你能打破三界战神的守护来到这里……可是他们没有告诉你我为什么会变成那样。",
                         "你究竟是怎么炼成纯阴妖气，又为什么要上天杀尽众神呢?");
        else
            *body = "在凤巢六层击败天、地、人三位战神，才能唤醒小白的肉身。";
        return true;
    }
    if (pPast8 == 2 && npcName == "孙悟空")
    {
        if (HasItem(rid, "金箍棒", 1))
            *body = Menu("将金箍棒交给孙悟空。", "交出金箍棒。");
        else
            *body = "将金箍棒交给#G孙悟空#W。";
        return true;
    }
    // ---------------- 九称：斧头帮的白虎 ----------------
    const int pTiger9 = Progress(rid, kQ9Tiger);
    if (pTiger9 == 0 && npcName == "至尊小宝")
    {
        *body = Menu("我真是流年不利，先前被碧桃娘子偷走了镜子。如今又有一个姑娘赖我偷了他的照妖镜。", "这是怎么回事?");
        return true;
    }
    if (pTiger9 == 1 && npcName == "白虎")
    {
        *body = Menu("消灭斧头帮后山的白虎。", "动手吧。");
        return true;
    }
    if (pTiger9 == 2 && npcName == "至尊小宝")
    {
        *body = "多谢你。还请你帮我把这照妖镜交还晶晶姑娘。";
        return true;
    }
    if (pTiger9 == 3 && npcName == "晶晶姑娘")
    {
        if (HasItem(rid, "照妖镜", 1)) *body = Menu("姑娘说的照妖镜可是这个?", "把照妖镜给她。");
        else *body = "先和#G晶晶姑娘#W对话。";
        return true;
    }
    if (pTiger9 == 4 && npcName == "至尊小宝")
    {
        *body = "这还差不多，我就不跟她一般见识了。";
        return true;
    }

    // ---------------- 九称：抹杀孙悟空 ----------------
    const int pWukong9 = Progress(rid, kQ9Wukong);
    if (pWukong9 == 0 && npcName == "玉皇大帝")
    {
        *body = Menu("你已经消灭了孙悟空流散在人界的几个身外身……天界决定彻底抹杀孙悟空的存在。", "真的要这么赶尽杀绝吗?");
        return true;
    }
    if (pWukong9 == 1 && npcName == "孙悟空")
    {
        *body = Menu("消灭孙悟空。", "动手吧。");
        return true;
    }
    if (pWukong9 == 2 && npcName == "孙悟空")
    {
        int t = Talk(rid, kQ9Wukong);
        static const char* kLine[3] = {
            "真郁闷，我的实力真的已经弱的这个地步了吗?但是你会比我更危险！",
            "天界给我命令是要杀死你！危险的反而是我？为什么？",
            "还不明白?你既然已经能够打败我，天界那些人也绝对不会放过你的。",
        };
        if (t < 0) t = 0;
        if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "天界……真的如此黑暗?" : "继续。");
        return true;
    }
    if (pWukong9 == 2 && npcName == "菩提祖师")
    {
        *body = Menu("你终于又回来了，没错。九生九死是天庭的一个局……", "一个天衣无缝的法子。");
        return true;
    }
    if (pWukong9 == 3 && npcName == "玉皇大帝")
    {
        *body = Menu("我们已经知道你去过了菩提老祖那里，也知道你虽然打败了孙悟空，但并没有彻底消灭他。",
                     "不对的是你们!");
        return true;
    }
    if (pWukong9 == 4 && npcName == "玉皇大帝")
    {
        int t = Talk(rid, kQ9Wukong);
        static const char* kLine[3] = {
            "你……居然能够胜过天界最强的力量……",
            "我不会再受你们摆布了。我会帮助悟空，让他能够和小白在一起。",
            "你不懂，这一切，都是为了三界的平衡……除非，你真的可以让他回心转意走上取经之路",
        };
        if (t < 0) t = 0;
        if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "我会做到的！" : "继续。");
        return true;
    }

    // ---------------- 九称：蟠桃园的山妖 ----------------
    const int pMount9 = Progress(rid, kQ9Mountain);
    if (pMount9 == 0 && npcName == "采星仙女")
    {
        *body = Menu("蟠桃园里居然来了两只山妖捣乱，把三千年一熟的蟠桃偷吃的干干净净，你能帮忙我去清理吗?",
                     "好，包在我身上。");
        return true;
    }
    if (pMount9 == 1 && npcName == "野山妖")
    {
        *body = Menu("解决蟠桃园里骚扰的野山妖。", "动手吧。");
        return true;
    }
    if (pMount9 == 1 && npcName == "山鬼")
    {
        *body = Menu("解决蟠桃园里骚扰的山鬼。", "动手吧。");
        return true;
    }
    if (pMount9 == 2 && npcName == "采星仙女")
    {
        *body = Menu("当年的齐天大圣孙悟空也曾经管理过蟠桃园，如果他还在的话，这些小鬼山妖怎么敢来嚣张啊?",
                     "呵呵，看起来你们还是很想念他的嘛。");
        return true;
    }
    // ---------------- 十称：九生九死 ----------------
    const int pNine = Progress(rid, kQ10Nine);
    if (pNine == 0 && npcName == "孙悟空")
    {
        if (HasItem(rid, "金箍", 1))
            *body = Menu("嘿嘿嘿，我当然知道，要想恢复我真正的力量，必须要戴上金箍……",
                         "把金箍交给他。");
        else
            *body = "将金箍交给#G孙悟空#W。";
        return true;
    }
    if (pNine == 1 && npcName == "孙悟空")
    {
        int t = Talk(rid, kQ10Nine);
        static const char* kLine[4] = {
            "可是，观音姐姐也说了，这是唯一的解决之道。",
            "什么唯一，那个女人不过是害怕惹事上身而已……除非你能像我一样通过九生九死的考验，我就答应你戴上这个金箍再保唐僧!",
            "一言为定，我也正想看看那个考验有多厉害。但是要怎么才能接受九生九死的考验呢?",
            "你去#R蟠桃园#W找一个叫做#R鸿蒙老祖#W的仙人，他会给你考验的。",
        };
        if (t < 0) t = 0;
        if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我这就去蟠桃园。" : "继续。");
        return true;
    }
    if (pNine == 1 && npcName == "鸿蒙老祖")
    {
        *body = Menu("这一万年来除了孙悟空以外从没有人通过这九生九死之考验，你真要尝试吗？",
                     "是，我要尝试。");
        return true;
    }
    if (pNine == 2 && npcName == "孙悟空")
    {
        int t = Talk(rid, kQ10Nine);
        static const char* kLine[6] = {
            "一万多年来，除了我以外，你是第二个能够通过九生九死之考验的人，也许我真的应该相信你",
            "你愿意戴上这金箍，保护取经人了吗?",
            "我答应你，如果取经人准备好了，我会保护他去西天。但，这并不是悔悟，我只想去亲自见一见佛祖，问他一个问题。",
            "你想问什么?",
            "我想知道:为什么出身不同的人不能相爱，为什么相爱不能相守……为什么一万年的痛苦折磨，换来的只是悔恨和欺骗。",
            "如果天与地都不能与我公道，那我就不怕与天地为敌，与佛祖为敌。",
        };
        if (t < 0) t = 0;
        if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我明白了。" : "继续。");
        return true;
    }

    // ---------------- 十一称：佛家宝物 ----------------
    const int pTre = Progress(rid, kQ11Treasure);
    if (pTre == 0 && npcName == "李世民")
    {
        *body = Menu("朕听闻佛门有至宝，可超度众生、消弭怨气。你既行走三界，可愿为朕去寻来？",
                     "我这就去寻访佛家宝物。");
        return true;
    }
    if (pTre == 1 && npcName == "玄奘")
    {
        int t = Talk(rid, kQ11Treasure);
        static const char* kLine[8] = {
            "阿弥陀佛，施主此来可是为了佛家宝物之事?",
            "佛门至宝，一为锦斓袈裟，一为九环锡杖，皆是如来佛祖赐下之物。",
            "只是这两件宝物，如今并不在寺中。",
            "当年佛祖曾将它们托付给天庭，以镇三界邪祟。",
            "施主若要寻得，需上天宫，问一问玉皇大帝。",
            "天宫之中，众仙或许知道宝物的下落。",
            "施主可先寻访王母娘娘、哪吒三太子、二郎真君、李靖天王、",
            "以及千里眼、南天王、仙女、太上老君与嫦娥仙子。",
        };
        if (t < 0) t = 0; if (t > 7) t = 7;
        *body = Menu(kLine[t], t >= 7 ? "我这就上天宫寻访。" : "继续。");
        return true;
    }
    if (pTre == 2 && npcName == "玉皇大帝")
    {
        int t = Talk(rid, kQ11Treasure);
        static const char* kLine[5] = {
            "朕已知你来意。佛门二宝，确实曾在天庭。",
            "不过多年前，宝物被一只玉狐仙盗走，下落不明。",
            "玉狐仙行踪飘忽，天宫众仙寻访多年也未得其踪。",
            "你先去问问天宫众仙，或许有人见过它的踪迹。",
            "问遍九位仙家，再回来见朕。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "我这就去寻访九位仙家。" : "继续。");
        return true;
    }
    if (pTre == 3 && (npcName == "王母娘娘" || npcName == "哪吒" || npcName == "二郎神" ||
                      npcName == "李靖" || npcName == "千里眼" || npcName == "南天王" ||
                      npcName == "仙女" || npcName == "太上老君" || npcName == "嫦娥"))
    {
        *body = Menu("佛门宝物之事？玉狐仙当年确实在普陀山一带出没，你不妨去普陀山看看。",
                     "多谢指点，我已寻访过仙家了。");
        return true;
    }
    if (pTre == 4 && npcName == "玉皇大帝")
    {
        int t = Talk(rid, kQ11Treasure);
        static const char* kLine[2] = {
            "九位仙家都问过了？如此，玉狐仙应当藏身普陀山。",
            "速去普陀山，寻那玉狐仙，夺回佛门二宝。",
        };
        if (t < 0) t = 0; if (t > 1) t = 1;
        *body = Menu(kLine[t], t >= 1 ? "我这就去普陀山。" : "继续。");
        return true;
    }
    if (pTre == 5 && npcName == "观音姐姐" && !GinActive(rid))
    {
        int t = Talk(rid, kQ11Treasure);
        static const char* kLine[4] = {
            "阿弥陀佛，施主可是为了那两件佛门至宝而来?",
            "玉狐仙本是我座下修行的狐仙，因贪念盗走宝物，堕落成妖。",
            "它如今就在普陀山中，你若能降服它，宝物自会归还。",
            "去吧，切记心存慈悲，莫要赶尽杀绝。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我这就去降服玉狐仙。" : "继续。");
        return true;
    }
    if (pTre == 6 && npcName == "玉狐仙")
    {
        *body = "玉狐仙狞笑着扑了上来——#R（关闭对话后点击玉狐仙进入战斗）";
        return true;
    }
    if (pTre == 7 && npcName == "观音姐姐" && !GinActive(rid))
    {
        *body = Menu("善哉，你已夺回锦斓袈裟与九环锡杖，速将它们交还玄奘法师吧。",
                     "我这就去化生寺。");
        return true;
    }
    if (pTre == 8 && npcName == "玄奘")
    {
        if (HasItem(rid, "锦斓袈裟", 1) && HasItem(rid, "九环锡杖", 1))
            *body = Menu("施主果然寻回了佛门至宝，阿弥陀佛。",
                         "把锦斓袈裟和九环锡杖交给玄奘。");
        else
            *body = "请把#G锦斓袈裟#W和#G九环锡杖#W交给玄奘。";
        return true;
    }

    // ---------------- 十一称：紫霞的金铃 ----------------
    const int pBell = Progress(rid, kQ11Bell);
    if (pBell == 0 && npcName == "紫霞")
    {
        int t = Talk(rid, kQ11Bell);
        static const char* kLine[16] = {
            "你来了……我等一个人，等了很久很久。",
            "我有一件东西，想托你带给他。",
            "这串金铃，是我当年亲手系在他身上的。",
            "可是他却再也没有回来过。",
            "他叫孙悟空，如今被压在五行山下，",
            "后来虽被放了出来，却再也不肯见我。",
            "我想把这串金铃还给他，告诉他，我从来没有恨过他。",
            "你可愿意替我走一趟?",
            "他在龙窟七层。",
            "见到他，请把金铃交给他。",
            "告诉他，紫霞一直在等他。",
            "若是他不肯收，你便告诉他，这是我最后的心愿。",
            "此去凶险，他性子又烈，你千万小心。",
            "若他动手，你也不必留情，只管打醒他。",
            "这串金铃，就托付给你了。",
            "去吧，我在这里等你的消息。",
        };
        if (t < 0) t = 0; if (t > 15) t = 15;
        *body = Menu(kLine[t], t >= 15 ? "我一定把金铃交到他手上。" : "继续。");
        return true;
    }
    if (pBell == 1 && npcName == "孙悟空")
    {
        if (GetNum(rid, kQ11Bell, "给铃") == 0)
        {
            if (HasItem(rid, "紫霞仙子的金铃", 1))
                *body = Menu("紫霞?……哼，她还记得我么。把金铃拿来!",
                             "把紫霞仙子的金铃交给孙悟空。");
            else
                *body = "请先把#G紫霞仙子的金铃#W带来。";
            return true;
        }
        int t = Talk(rid, kQ11Bell);
        static const char* kLine[10] = {
            "这铃铛……是她亲手系的，这么多年了，还留着。",
            "她说什么?让我回去?",
            "回去做什么，再看她一眼，再痛一次么。",
            "我早已不是当年的齐天大圣了。",
            "你回去告诉她，就当我已经死了。",
            "……不，你告诉她，我不配。",
            "我这一身罪孽，早就洗不干净了。",
            "她若还念着我，就让她忘了我吧。",
            "你若再劝，我便连你一起打!",
            "来吧，让我看看你有没有这个本事。",
        };
        if (t < 0) t = 0; if (t > 9) t = 9;
        *body = Menu(kLine[t], t >= 9 ? "那就得罪了（关闭对话后点击孙悟空开战）。" : "继续。");
        return true;
    }
    if (pBell == 2 && npcName == "紫霞")
    {
        int t = Talk(rid, kQ11Bell);
        static const char* kLine[3] = {
            "他……他真的这么说么?",
            "这个呆子，这么多年了，还是这么倔。",
            "谢谢你。这五根孔雀明王羽，你收下吧。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "不必客气。" : "继续。");
        return true;
    }

    // ---------------- 十一称：夕阳武士 ----------------
    const int pSam = Progress(rid, kQ11Samurai);
    if (pSam == 0 && npcName == "夕阳武士")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[12] = {
            "看来我不应该来!",
            "现在知道已经太晚了！",
            "嗯？这两个人是... ... ...",
            "留下点回忆行不行？",
            "我不要回忆!要的话留下你的人!",
            "那样只是得到我的肉体，并不能得到我的灵魂。我已经有爱人了，我们不会有结果的。你让我走吧!",
            "这，这不是大圣和紫霞仙子吗？他们怎么会在这里.... ？",
            "好!我让你走可以，不过临走前你要亲我一下!",
            "我怎么说也是个夕阳武士，你叫我亲我就亲，那我的形象不是全毁了!",
            "你说谎!你不敢亲我因为你还喜欢我。我告诉你，如果这次你拒绝我的话，你会后悔一辈子的!",
            "后悔我也不会亲!只能怪相逢恨晚，造物弄人!",
            "那个眼神.....为什么.....我觉得那么熟悉.....他们就是大圣和紫霞仙子。可是，他们不是已经....？对了，三界之事，去找菩提那老头儿问问。",
        };
        if (t < 0) t = 0; if (t > 11) t = 11;
        *body = Menu(kLine[t], t >= 11 ? "我这就去方寸山问菩提祖师。" : "继续。");
        return true;
    }
    if (pSam == 1 && npcName == "菩提祖师")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[14] = {
            "年轻人，看到你老夫就知道没好事儿，又想干嘛呀？",
            "哦..原来是那两个人的事情，你猜得没错，孙悟空和紫霞仙子确实和他们有关联。",
            "因为那两个人是孙悟空和紫霞仙子的化身。",
            "化身？？可是他们不是.已经...... ..",
            "嗯，我知道你想说什么，其实这两个人，是由孙悟空和紫霞仙子的情爱之心所化成的身外之身。",
            "身外之身？？",
            "对，紫霞仙子虽然一心痴恋我那个逆徒，但却注定有缘无份。",
            "两人情爱纠缠，体内神识便化为了两个身外之身，留在人间界，纠缠不休。",
            "那... ...他们两个不是好.怜.... ",
            "这是他们的宿命，身外之身虽是情爱之心化成，但一样有人的喜，怒，哀，乐。",
            "不行，大圣和紫霞仙子已经痛苦一生，我要去帮助他们。",
            "帮助他们？？怎么帮？？",
            "我要附身在他们身上，帮他们说出心里说不出的那句话，打破他们的宿命。",
            "这... .谈何容易，除非有佛祖那样通天彻地的法力。不过，除非你能拿到地府的法宝附魂珠……",
        };
        if (t < 0) t = 0; if (t > 13) t = 13;
        *body = Menu(kLine[t], t >= 13 ? "附魂珠在平等王那里，我去找他。" : "继续。");
        return true;
    }
    if (pSam == 2 && npcName == "平等王")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[7] = {
            "哇哈哈哈哈，要附魂珠啊，有有有，借去用那更没问题。",
            "不过，俺也有个小小的要求。",
            "哈哈哈，其实不是什么大事，俺最近闷得无聊，赌瘾又犯了。",
            "我知道你家财无数，快来陪本大王过个赌瘾先。",
            "啊，要我陪你赌钱啊...那可是我辛辛苦苦赚来的... ",
            "哎呀呀，以你那亿万家财，赌点小钱算个啥，10万两师贡1注，只要你赢了,附魂珠你就拿走!",
            "嘿嘿，怎么样，考虑好了没有，我们就来个赌大小。",
        };
        if (t < 0) t = 0; if (t > 6) t = 6;
        *body = Menu(kLine[t], "我想想。");
        return true;
    }
    if (pSam == 3 && npcName == "平等王")
    {
        *body = "嘿嘿，怎么样，考虑好了没有，我们就来个赌大小。\nmenu\n1|好，我押大\n2|好，我押小\n99|我再想想.....";
        return true;
    }
    if (pSam == 4 && npcName == "平等王")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[12] = {
            "哇哈哈哈，爽，爽，我好久没这么爽地赌过一把了",
            "平等王，愿赌服输，我赢了，你该把附魂珠交出来了吧。",
            "啊....那个.... ..这个...",
            "嗯？怎么.......？？",
            "嘿嘿，其实....其实....附魂珠现今,现今不在俺这里。",
            "你说什么！！！",
            "嘿嘿，是这样的，前几天我赌瘾犯了，就去找东海龙王过瘾，结果把附魂珠输给他了。",
            "我虽是年轻人，可也不是你消遣玩的对象.....",
            "哎呀呀，息怒息怒，你能敌十万天兵，老阎我可不敢惹呀。",
            "那你说怎么办？？",
            "嘿嘿，放心，俺友情赞助你一张“移魂换魄简”，可以变成任何人的样貌，东西是马面保管着。",
            "那还快拿出来啊。",
        };
        if (t < 0) t = 0; if (t > 11) t = 11;
        *body = Menu(kLine[t], t >= 11 ? "我去地狱迷宫四层找马面。" : "继续。");
        return true;
    }
    if (pSam == 5 && npcName == "马面")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[4] = {
            "是大王的旨意，那没问题，上仙拿去便是。不过，既然上仙在此，马面有一个不情之请。",
            "马面还负责保管地府用以引导枉死之魂的引魂灯。但这灯前几日被天一神将借走，后来就再无音信。",
            "不知上仙可愿施与援手。否则阎罗王查问起来，马面可担待不起。",
            "多谢上仙。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "这事儿包在我身上，我去龙窟四层找天一神将。" : "继续。");
        return true;
    }
    if (pSam == 6 && npcName == "天一神将")
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[4] = {
            "不错，引魂灯是在我这里，你想拿去，也没问题。不过我有个条件。",
            "听说你曾经打败了天庭最后的力量，又通过了九生九死的考验，我想和你比试比试。",
            "（怎么这些人都这样）如果你输了，就把引魂灯交出来，是吗？",
            "哼，打过我再说吧。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "那就动手吧（关闭对话后点击天一神将开战）。" : "继续。");
        return true;
    }
    if (pSam == 7 && npcName == "马面" && GetNum(rid, kQ11Samurai, "交灯") == 1)
    {
        int t = Talk(rid, kQ11Samurai);
        static const char* kLine[5] = {
            "这是上仙需要的“移魂换魄简”,请上仙收下。",
            "不过还要提醒上仙，这个简贴#R只能使用三次#W！",
            "啊？？只能用三次？？这个平等王，这不是坑我么？",
            "呵呵，上仙不用担心，其实如果上仙还需要简贴，马面这里还有，不过依地府规矩，1万师贡1张。",
            "这么贵，这不是敲竹杠嘛，罢了罢了，先去试试再说。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "我去水晶宫找东海龙王。" : "继续。");
        return true;
    }
    if (pSam == 7 && npcName == "马面")
    {
        if (HasItem(rid, "引魂灯", 1))
            *body = Menu("啊，果然是引魂灯，多谢上仙。",
                         "把引魂灯交给马面。");
        else
            *body = "请把#G引魂灯#W交给马面。";
        return true;
    }
    if (pSam == 8 && npcName == "东海龙王")
    {
        if (HasItem(rid, "移魂换魄简", 1))
        {
            int t = Talk(rid, kQ11Samurai);
            static const char* kLine[5] = {
                "啊，原来是龟千岁，寡人此有一至宝，唯有卿才使寡人信任，万望卿妥善保管，为寡人分忧。",
                "嘿嘿，这不就到手了么，龙王呀龙王，你看看我是谁？",
                "啊，怎么.....你... ..你好大的胆子!",
                "嘿嘿，龙王，这东西反正你也是赌来的，就借我用用，用完自会归还。",
                "啊....气死寡人了！！！",
            };
            if (t < 0) t = 0; if (t > 4) t = 4;
            *body = Menu(kLine[t], t >= 4 ? "哈哈哈哈，东西到手了。" : "继续。");
            return true;
        }
        *body = "你是何人？？寡人不是说过，除非龟千岁亲来，寡人才会将附魂珠托付于他么？";
        return true;
    }
    if (pSam == 9 && npcName == "夕阳武士")
    {
        if (HasItem(rid, "附魂珠", 1))
            *body = Menu("（他静静地看着远处，像是等着什么。）",
                         "把附魂珠用在夕阳武士身上。");
        else
            *body = "请把#G附魂珠#W带来。";
        return true;
    }

    // ---------------- 十二称：度亡经 ----------------
    const int pDu = Progress(rid, kQ12DuWang);
    if (pDu == 0 && npcName == "刘伯钦")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[6] = {
            "这位兄弟请慢行，前山多虎，还是小心为上。",
            "呵呵，你这人倒有趣，谢了.不过只有老虎怕我，我可不怕老虎。",
            "哦?听你这么说，莫非你就是去西天取经之人? ? ",
            "嗯，你是谁呀，怎么知道取经人的事情。",
            "在下是这里的猎户，叫刘伯钦，专司杀虎猎豹。前几日梦中见到已故去的老父，说他不知何故，在地府轮回不得超生，唯有西行取经之人方能助他解脱。",
            "哈哈，我不是取经人，不过超度你父亲亡魂，这是小事一桩，就让我帮你这个小忙吧。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我这就去地府打听。" : "继续。");
        return true;
    }
    if (pDu == 1 && npcName == "黑无常")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[4] = {
            "喂，小黑，我又来啦。那四圣庄有个猎户刘伯钦，他老父亡魂不得超生，在地狱轮回受苦，这是怎么回事? ?",
            "啊.. ..这....你... ..你怎么管得这么多啊。",
            "嗯?你说什么? ?",
            "没，没，这事儿不归我管啊，亡魂超生这事儿，....应该是秦广王负责吧。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "哼，我去问秦广王。" : "继续。");
        return true;
    }
    if (pDu == 2 && npcName == "秦广王")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[3] = {
            "啊，上..... 上仙明鉴，....小王都是管些杂事，这.这实在不管小王事啊。上仙不如去问问卞城王。",
            "秦广王，你胆子不小啊，居然呼来喝去地消遣我! !",
            "上... ...上仙饶命，只是那刘伯钦老父在生时曾经咒骂地府阎罗，所以阎王下令罚他在地府苦修三百年才得超生，由黑无常监管。可.... 可不是小王故意刁难。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "原来又是黑无常，我去找他算账。" : "继续。");
        return true;
    }
    if (pDu == 3 && npcName == "黑无常")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[6] = {
            "小黑! ! !你是不是觉着这地府清静得很，想闹点什么事儿出来才高兴啊??",
            "哎呀，俺可不敢，不敢啊。你何必为一个凡人动这么大气呢。",
            "哼，身为神仙，怎可随意刁难凡尘众生，你不觉得你很过分吗?",
            "哎呀，咱... .咱们好商量嘛。况且那是天庭的旨意，老阎我也不敢违背啊。不过咱们这交情，当然要帮你想法子啦。",
            "你有什么法子? ?",
            "其实也不难，听说化生寺有一卷#R《度亡经》#W是如来亲传，有超度鬼神的大法力，你把那卷《度亡经》拿来就不用玉帝旨意了。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "嗯，去化生寺看看。" : "继续。");
        return true;
    }
    if (pDu == 4 && npcName == "空慈方丈")
    {
        int t = Talk(rid, kQ12DuWang);
        static const char* kLine[6] = {
            "阿密陀佛，施主要《度亡经》? ?",
            "对，方丈，这可是救人的大事儿，一卷经文，度亡魂超生，想来方丈不会吝嗇吧。",
            "非也，不是老衲吝啬。这《度亡经》乃我佛如来亲传真经，也因此我佛如来在经文上手书了#R大明天王咒#W。",
            "大明王天咒，难道.....? ?",
            "不错，此经由大明王天镇护，要得此经者，须得先经受大明王天的试炼。",
            "听说大明王天法力.....但为了救人，也顾不得那许多了，姑且试一试吧。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我接受试炼（关闭对话后点击空慈方丈开战）。" : "继续。");
        return true;
    }
    if (pDu == 5 && npcName == "刘伯钦")
    {
        if (HasItem(rid, "度亡经", 1))
            *body = Menu("只要念这《度亡经》....就可以超度亡父了? ? ......大恩大德，叫我怎么回报... ...",
                         "把度亡经交给刘伯钦。");
        else
            *body = "请把#G度亡经#W带给刘伯钦。";
        return true;
    }

    // ---------------- 十二称：玄奘身世 ----------------
    const int pXz = Progress(rid, kQ12Xuanzang);
    if (pXz == 0 && npcName == "殷温娇")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[7] = {
            "看这位小兄弟似乎修为非凡，我有一事请托，不知可否。",
            "夫人请讲，只要我能帮到的，一定尽力。",
            "实不相瞒... .现在坐在这江洲府衙大堂上的知府刘洪，其实....只是一个强盗! !",
            "啊....? ?这. ..刘知府.. ..不是夫人之夫吗?",
            "他哪里是我相公，我相公陈光蕊，十八年前已经被他害死，扔入了江中。我因为怀了相公的孩子，只得忍辱负重，将孩子生了下来。",
            "可恶，竟然还有这种人面兽心的家伙，夫人，你放心，我这就去为你相公报仇。",
            "这恶贼恶贯满盈，我想请你先帮我找到我的孩儿。十八年前我写了一封血书，把孩子和血书一块儿放在了#R金山寺#W门外。",
        };
        if (t < 0) t = 0; if (t > 6) t = 6;
        *body = Menu(kLine[t], t >= 6 ? "夫人放心，我这就去金山寺。" : "继续。");
        return true;
    }
    if (pXz == 1 && npcName == "法明方丈")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[8] = {
            "方丈！十八年前可曾见到一个小孩。",
            "你问那孩子...唉",
            "法明长老，究竟那孩子是生是死，现在何处? ?",
            "十八年了，老衲还以为不会再有人来过问此事...",
            "十八年前究竟发生了何事？ ",
            "十八年前，老衲在寺门外捡到一个孩子，那孩子身上裏着一封血书。为了怕那刘洪下毒手，老衲让他剃度为僧，现今正在长安化生寺中。",
            "法明长老，你说的莫非是... ..",
            "不错，那孩子正是化生寺的玄奘大师。这里就是那封#R血书#W，希望施主能帮玄奘解开身世。",
        };
        if (t < 0) t = 0; if (t > 7) t = 7;
        *body = Menu(kLine[t], t >= 7 ? "长老请放心，我一定尽心竭力。" : "继续。");
        return true;
    }
    if (pXz == 2 && npcName == "玄奘")
    {
        if (HasItem(rid, "血书", 1))
            *body = Menu("施主手中那是……什么?？",
                         "把血书交给玄奘。");
        else
            *body = "请先去金山寺拿回#G血书#W。";
        return true;
    }
    if (pXz == 3 && npcName == "玄奘")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[3] = {
            "这- .这是真的吗? ?我....我竟然不是孤儿，我....我竟然还有娘亲! ! !",
            "玄奘大师且先别悲伤，咱们还要先找到你父亲尸首，让你一家团聚。",
            "父亲被恶贼所害，尸首沉入江中，怎么还能找到。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "我去龙宫问问东海龙王。" : "继续。");
        return true;
    }
    if (pXz == 3 && npcName == "东海龙王")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[7] = {
            "嗯，竟然是你，上次骗我宝珠，本王还没和你算帐，你又来干什么? ?",
            "哎呀，不过是一颗珠子而已，身为四海龙王，就别这么小家子气嘛。今天来找你是想请你帮忙找人的。",
            "找谁?",
            "陈光蕊。",
            "陈光蕊.....你---你真会找地方，他是本王的恩公。",
            "当年我修道未满时误被渔人捉去，是恩公将我买下放生。后来他被贼人所害沉入江中，我查问地府知道他阳寿未尽，因此以龙宫镇魂之物镇住他的魂魄，请他住在龙宫之中。",
            "妙极了，这下玄奘大师他们就可以一家团聚了，我这就去告诉殷夫人。",
        };
        if (t < 0) t = 0; if (t > 6) t = 6;
        *body = Menu(kLine[t], t >= 6 ? "我这就去告诉殷夫人。" : "继续。");
        return true;
    }
    if (pXz == 4 && npcName == "殷温娇")
    {
        if (HasItem(rid, "血书", 1))
            *body = Menu("这... ...这确实是我当年所写的血书，...... 你真找到我孩儿了? ?",
                         "把血书交给殷温娇。");
        else
            *body = "请带着#G血书#W回来。";
        return true;
    }
    if (pXz == 5 && npcName == "殷温娇")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[3] = {
            "这... ...这确实是我当年所写的血书，...... 你真找到我孩儿了? ?",
            "夫人请宽心，你孩儿身在人世，而且佛法精深，现在是长安城人人景仰的玄奘大师。陈相公被龙王救下，很快就可以还阳和夫人团聚。",
            ".....这是真的..天哪.....恩人，你让我怎么报答你呢? ?",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "那恶贼就让我去惩戒。" : "继续。");
        return true;
    }
    if (pXz == 5 && npcName == "刘洪")
    {
        int t = Talk(rid, kQ12Xuanzang);
        static const char* kLine[3] = {
            "哼，想不到舒服了十几年，居然被你这个好事的家伙给戳破了。老子享受不你也别想活。",
            "呵呵，刘洪，你那点道行，还不放在我眼里。",
            "哼哼，老子这十几年学了修山之道，正好在你身上试试用场! ! ",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "不自量力（关闭对话后点击刘洪开战）。" : "继续。");
        return true;
    }

    // ---------------- 十二称：四圣戏禅心 ----------------
    const int pFour = Progress(rid, kQ12Four);
    if (pFour == 0 && npcName == "老妇人")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "你是西去灵山的修行之人?嗯，老身也是礼佛之人，今日便请在此歇息一宿，明日再行。",
            "多谢老夫人，看老夫人似乎心事重重，是否遇到什么为难之事? ?",
            "唉，老身夫君早逝，只留下三个女儿。可是最近几天不知怎么回事，三个女儿都愁眉不展，让老身忧心不已。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "老夫人的事就是我的事，我去问问三位小姐。" : "继续。");
        return true;
    }
    if (pFour == 1 && npcName == "三小姐")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[4] = {
            "啊，你说什么?你可以帮我解决难题，真的吗? ",
            "三小姐且先说说是什么疑难之事。",
            "附近有个山贼，前几天找上门，居然说要纳我为妾。我不想答应，但是又怕那山贼难为我的家人。你能帮我吗?",
            "哼哼，我当什么事呢，原来就一个小小山贼，我这就去帮你教训他。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我这就去教训那山贼。" : "继续。");
        return true;
    }
    if (pFour == 2 && npcName == "山贼")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[4] = {
            "喂，你就是那个要强娶四圣庄三小姐的山贼吗?",
            "你这家伙是什么人? ?敢来管我的事情。",
            "你别管我是什么人，识相的话，老老实实打消了这份念头。",
            "就凭你，哼哼，胜得了我手中这口刀再说吧。 ",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "动手吧（关闭对话后点击山贼开战）。" : "继续。");
        return true;
    }
    if (pFour == 3 && npcName == "黄哥")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "四圣庄? ?你一定是遇到了那个千年老树精。",
            "千年树精？？",
            "对，那是一棵千年古树，树皮坚韧无比。除非找北俱的沙铁匠，要到他那颗祖传的#R金铭石#W，才有可能击败这个妖怪。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "我去北俱芦洲找沙铁匠。" : "继续。");
        return true;
    }
    if (pFour == 4 && npcName == "沙铁匠")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[4] = {
            "金铭石，既然是恩人你要，当然没问题，只是....恩人你来晚了呀。",
            "来晚了? ?怎么回事? ?",
            "金铭石.....已经被五指山的老猴精抢走了，我无力反抗。",
            "老猴精?这种小妖也敢放肆，你放心，我负责将金铭石给你夺回来。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我这就去五指山。" : "继续。");
        return true;
    }
    if (pFour == 5 && npcName == "老猴精")
    {
        *body = Menu("这金铭石如今是我的了，识相的快滚!",
                     "少废话（关闭对话后点击老猴精开战）。");
        return true;
    }
    if (pFour == 6 && npcName == "山贼")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[4] = {
            "嗯?又是你，上次被教训得还不够吗?",
            "妖孽，你以为这次还能猖狂，看我破了你的妖术。",
            "哈哈哈，我这千年树皮坚韧无比，你有什么办法可以对付我? ?",
            "妖孽，你可知金铭石？",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "受死吧（关闭对话后点击山贼开战）。" : "继续。");
        return true;
    }
    if (pFour == 7 && npcName == "三小姐")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "啊! !你....你真的打败那个山贼了? ?",
            "是，那其实不是普通山贼，而是得道的千年树妖，不过已经被我打败了。",
            "....太好了,你真是我的大恩人。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "我再去看看别的小姐。" : "继续。");
        return true;
    }
    if (pFour == 8 && npcName == "二小姐")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[2] = {
            "二小姐最近是否遇到什么烦心之事，可方便告之吗?",
            "是这样的，我有一件#R手镯#W，非常喜欢。但前段日子不小心将它失落了，后来听说在洛阳满堂春有这件手镯。",
        };
        if (t < 0) t = 0; if (t > 1) t = 1;
        *body = Menu(kLine[t], t >= 1 ? "我去洛阳帮你找回来。" : "继续。");
        return true;
    }
    if (pFour == 9 && npcName == "满堂春")
    {
        *body = Menu("什么?你说这件手镯是四圣庄二小姐的? ?可这是我花一万两银子买来的呀。这样吧，你拿一万两师贡，我就把手镯转让给你。",
                     "给他一万两师贡换手镯。");
        return true;
    }
    if (pFour == 10 && npcName == "满堂春")
    {
        *body = Menu("师贡带来了么?一手交钱一手交镯。",
                     "给他一万两师贡换手镯。");
        return true;
    }
    if (pFour == 11 && npcName == "二小姐")
    {
        if (HasItem(rid, "手镯", 1))
            *body = Menu("啊，这就是我的手镯? ?",
                         "把手镯交给二小姐。");
        else
            *body = "请先去洛阳满堂春处取回#G手镯#W。";
        return true;
    }
    if (pFour == 12 && npcName == "大小姐")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[5] = {
            "啊，你... .... 你就是二妹，三妹说的那个修为高深之人？",
            ".....大小姐的声音为什么....? ?",
            "唉，我也不知道为什么，前些日子得上这个怪病后，就一直如此了。上日梦到一位金甲神人说，需得用傲来国圣殿内的#R九叶琼芝草#W才能治好。",
            "哦，傲来国呀，这容易，我片刻就能取来。",
            "并不是那么容易，要得这九叶琼芝草，需得经受两重考验，门口还有一位守禅僧长年守护。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "大小姐放心，我一定帮你治好这病。" : "继续。");
        return true;
    }
    if (pFour == 13 && npcName == "守禅僧")
    {
        *body = Menu("阿弥陀佛，殿内保存着圣物，外人岂可轻易进入。",
                     "我奉如来佛谕而来。");
        return true;
    }
    if (pFour == 14 && npcName == "雷鸟怪")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "嘿嘿，我告诉你，我现在可是与天齐寿，与仙同级哟。",
            "嗯?这么得意，有什么好事吗? ? ",
            "哼哼，你们凡夫俗子岂能知道傲来国九.....啊哟，这种好事，不说! !不说！！！",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "这家伙鬼鬼祟祟，长得跟魔王寨的雷鸟精好像，去问问。" : "继续。");
        return true;
    }
    if (pFour == 15 && npcName == "雷鸟")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "哎呀，竟然是无所不能的偶像啊，真.....太荣幸了！！！",
            "这...... (没有那么夸张吧)，我来找你，是有事问你。",
            "傲来里的那家伙，啊哈，他是我的兄弟，既然老大有事找他，包在我身上。等我写书信一封。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "那就多谢啦。" : "继续。");
        return true;
    }
    if (pFour == 16 && npcName == "雷鸟怪")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[3] = {
            "嗯，既然是我哥哥要我帮你，那就告诉你吧，前几日我从灵山偷出了一张如来佛谕。",
            "哈哈，这真是得来全不费工夫，那佛谕呢? ",
            "既然你是我哥哥的崇拜对象，那就帮你一次，那，这就是佛谕，拿去吧。",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "多谢。" : "继续。");
        return true;
    }
    if (pFour == 17 && npcName == "守禅僧")
    {
        *body = Menu("阿弥陀佛，既有如来佛谕，施主请进。",
                     "进殿采九叶琼芝草。");
        return true;
    }
    if (pFour == 17 && npcName == "琼芝草苗")
    {
        *body = Menu("九叶琼芝草终于长出了九片叶子。",
                     "采下九叶琼芝草。");
        return true;
    }
    if (pFour == 18 && npcName == "大小姐")
    {
        if (HasItem(rid, "九叶琼芝草", 1))
            *body = Menu(".....这就是九叶琼芝草? ?",
                         "把九叶琼芝草交给大小姐。");
        else
            *body = "请先把#G九叶琼芝草#W带来。";
        return true;
    }
    if (pFour == 19 && npcName == "老夫人")
    {
        int t = Talk(rid, kQ12Four);
        static const char* kLine[5] = {
            "真的吗? ?老身的三个女儿真的都...恩人，叫老身怎么感谢你呢。这样吧老身愿将一女许与恩人为妻。",
            "多谢老夫人美意，但我是修行之人，不敢受这些红尘之物。",
            "呵呵，果然不错，看来老身没有看错你呀。",
            "嗯? ?这是什么意思...啊，怎么突然如此仙气纵横，莫非....? ?",
            "不错，老身并非凡人，老身的三个女儿也皆是幻象，我等乃是黎山老母，观音姐姐，普贤菩萨，文殊菩萨，特来此四圣庄考验你西行修真之心。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "多谢菩萨，修真之心不敢稍有懈怠。" : "继续。");
        return true;
    }

    // ---------------- 十三称：取经路上 ----------------
    const int pRoad = Progress(rid, kQ13Road);
    if (pRoad == 0 && npcName == "仙女姐姐")
    {
        *body = Menu("你来得正好，日前菩萨为取经人寻访弟子，点化了猪八戒和沙和尚，可是他们又突然不愿去了，你若有暇，可否帮我去问个究竟。",
                     "我去问问猪八戒。");
        return true;
    }
    if (pRoad == 1 && npcName == "猪八戒")
    {
        int t = Talk(rid, kQ13Road);
        static const char* kLine[11] = {
            "喂，老猪，你搞什么啊，西行取经，是多好的修真机会，你居然不愿意去?",
            "这个.....那个...",
            "扭扭捏捏干什么啊，你不替自己想，也要替嫦娥仙子想想吧。",
            "唉，谁说我不想去。可是，我的兵器前几天被人偷走了，怎么去西天啊。",
            "啊，竟然有这回事，你的九齿钉耙不见了啊，那你刚才怎么不说? ?",
            "这...随身兵器被偷，多没面子啊。",
            "真是受不了你，堂堂男子汉，居然还这么讲究面子，被谁偷去了?我去帮你找回来。",
            "我也不知道是谁偷去的，本来洛阳城的胜天籁可以感应宝气，但他是仙身，我是妖身，所以....",
            "胜天籁? ?",
            "没错，胜天籁其实是天宫兵库司的仙人，专管天下神兵，能感应出任何兵器的所在。",
            "好吧，我帮你去问问他。",
        };
        if (t < 0) t = 0; if (t > 10) t = 10;
        *body = Menu(kLine[t], t >= 10 ? "我这就去洛阳找胜天籁。" : "继续。");
        return true;
    }
    if (pRoad == 2 && npcName == "胜天籁")
    {
        int t = Talk(rid, kQ13Road);
        static const char* kLine[4] = {
            "九齿钉耙? ?这是炼自太上老君炉中的宝物，集九海精英而成，乃天地之无上神兵。",
            "打住!打住!我是问兵器的下落，不是问你它的出处。",
            "让我看.....嗯，这九齿钉耙应该在狮驼岭一带，不过那里妖气弥漫，具体就探不清了。",
            "狮驼岭，好，就去那里走一趟。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "我去狮驼岭。" : "继续。");
        return true;
    }
    if (pRoad == 3 && npcName == "多头神魔")
    {
        int t = Talk(rid, kQ13Road);
        static const char* kLine[4] = {
            "嘿嘿，想不到居然天上的宝贝我也能搞到，献给三位大王，我就是三人之下万人之上了。",
            "搞到了什么宝贝啊？",
            "就是炼自天宫太上老君炉中的九齿钉耙啊，想不到在高老庄被我拿到。",
            "说得对，我也是得来全不费工夫，偷宝贝的死妖怪，吃我一招!",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "动手（关闭对话后点击多头神魔开战）。" : "继续。");
        return true;
    }
    if (pRoad == 4 && npcName == "猪八戒")
    {
        if (HasItem(rid, "九齿钉耙", 1))
            *body = Menu("啊，果然是我的钉耙，谢谢你，这下我可以安心帮助取经人前往西天了。",
                         "把九齿钉耙交给猪八戒。");
        else
            *body = "请把#G九齿钉耙#W带回来。";
        return true;
    }
    if (pRoad == 5 && npcName == "沙和尚")
    {
        int t = Talk(rid, kQ13Road);
        static const char* kLine[3] = {
            "喂，沙和尚，你被贬下凡，不一直就求修成正果，重回天庭吗?怎么这么大好的机会还不愿意去啊?",
            "....... .我. ......我是个带罪之身，怎么可以去西天取经。",
            "(嗯，看来这家伙是心结未解。解铃还需系铃人，去天宫找王母娘娘问问看)",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "我去天宫找王母娘娘。" : "继续。");
        return true;
    }
    if (pRoad == 6 && npcName == "王母娘娘")
    {
        int t = Talk(rid, kQ13Road);
        static const char* kLine[5] = {
            "沙和尚? ?我记起来了，他本是保管我琉璃盏的神将，因为被孙悟空打碎了琉璃盏，被贬下了凡间。",
            "娘娘可知道，这沙和尚因为心中对此事不能释怀，竟然甘愿放弃修成正果的机会。",
            "什么... .竟有这样的事情。若是因我的关系，而让他不能修成正果，老身也不能心安啊。",
            "其实方法很简单，只要娘娘肯给我一样物品做个记认，去告知他天庭已不再追究此事。",
            "好，那老身就以玉帝诏书一封，正式赦免他的罪过。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "多谢娘娘。" : "继续。");
        return true;
    }
    if (pRoad == 7 && npcName == "沙和尚")
    {
        if (GetNum(rid, kQ13Road, "给诏") == 0)
        {
            if (HasItem(rid, "诏书", 1))
                *body = Menu("...这是真的，这是真的诏书，天庭终于赦免我了。",
                             "把玉帝诏书交给沙和尚。");
            else
                *body = "请先去天宫拿玉帝诏书。";
            return true;
        }
        int t = Talk(rid, kQ13Road);
        static const char* kLine[6] = {
            "没错，这下你还有什么顾虑呢，去西天吧。",
            "心魔:哼哼，没那么容易，沙和尚，你以为一纸诏书就能免了你的罪过，做梦! !",
            "(这.. ..这是沙和尚的心魔! !好厉害，竟能成形)。",
            "我不会再上你的当了，今天我要把你彻底消灭，摆脱你的控制。",
            "心魔:嘿嘿，你想得倒美，我即是你，你即是我。",
            "哼，妖精，凭他自己的力量，可能不行，但是还有我呢!",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "点沙和尚开战。" : "继续。");
        return true;
    }

    // ---------------- 十三称：偷吃人参果 ----------------
    const int pGin = Progress(rid, kQ13Ginseng);
    if (pGin == 0 && npcName == "明月")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[7] = {
            "喂，清风，听说过些日子有取经人来。师父要我们用人参果款待他，是佛家，我们是道家，素无往来，为什么要这么厚重款待呢?",
            "你不知道，我听师父说，那取经人乃是如来弟子金禅子转世，金禅子前世在讲经会和师父有奉茶之谊。",
            "哦，是这样啊，我就说么，人参果如此珍贵之物，怎么会拿给一个外人享用。",
            "嘘，有人来了.....别让外人听去了这宝物的秘密。",
            "嗯? ?这两个小道童刚才似乎在说什么人参果... ..",
            "嗯，看来我在这里的话，那两个小道童是不会再说了，怎么办才好呢? ?",
            "对了，同为道家，去问问袁天罡那老头儿，看他知不知道。",
        };
        if (t < 0) t = 0; if (t > 6) t = 6;
        *body = Menu(kLine[t], t >= 6 ? "去找袁天罡。" : "继续。");
        return true;
    }
    if (pGin == 1 && npcName == "袁天罡")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[6] = {
            "什么，你.-..你想知道人参果的事...这..",
            "老头儿，同为道家修行之人，你可别说你不知道呀。",
            "这....哎呀，实话告诉你吧，那人参果是镇元大仙之物，他是地仙之祖，我可惹不起他。",
            "喂，老头儿，解决孙悟空的事情，你可欠了我不少人情债哟，你帮我摆平那两个小道童就行了。",
            "罢了罢了，就算还你个人情，你非五庄观之人，这样去听清风明月说话，当然不妥，如果变成野物.....",
            "对呀，我怎么没想到，你等着，我这就去找个野物来，你就略施小法。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "我这就去捉只毒蜂。" : "继续。");
        return true;
    }
    if (pGin == 2 && npcName == "袁天罡")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[3] = {
            "怎么样，老头儿，变成蜜蜂，该没有问题了吧。",
            "嗯，好，我在你身上施下幻化之术，你就以蜜蜂之形去五庄观吧。",
            "这老袁，这么怕事....",
        };
        if (t < 0) t = 0; if (t > 2) t = 2;
        *body = Menu(kLine[t], t >= 2 ? "去五庄观偷听。" : "继续。");
        return true;
    }
    if (pGin == 3 && (npcName == "清风" || npcName == "明月"))
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[7] = {
            "清风，这下没有外人在，说说也不打紧吧，如果能吃到一个... ...",
            "别胡思乱想，那人参果三千年一开花，三千年一结果，还得一万年才能吃。",
            "哇塞，人参果功效这么好......再听听！",
            "人参果和五行相克，遇金而落，遇木而枯，遇水而化，遇火而焦，遇土而入，只有用金击子和丹盘才能得下。",
            "取果用的金击子和丹盘在这两个小道童身上啊，有什么办法可以搞到呢? ?",
            "好啦好啦，别说啦，我辈修真之人，不可妄动这些嗔念。",
            "嗯，对付这两个小道童，还是不能来硬的，好象南天王那里有瞌睡虫这种东西。",
        };
        if (t < 0) t = 0; if (t > 6) t = 6;
        *body = Menu(kLine[t], t >= 6 ? "去天宫找南天王要瞌睡虫。" : "继续。");
        return true;
    }
    if (pGin == 4 && npcName == "南天王")
    {
        if (Talk(rid, kQ13Ginseng) == 0) SetTalk(rid, kQ13Ginseng, 1);
        *body = Menu("天王好久不见啦，今天我是冲着天王你的#R瞌睡虫#W来的。天王尽可以幻化分身，我们寻找为准。",
                     "我找到天王的化身了。");
        return true;
    }
    if (pGin == 5 && npcName == "王五")
    {
        *body = Menu("嘿嘿，天王，还是被我找到了哟。行了行了，算你赢行了吧！",
                     "原来王五就是南天王的化身。");
        return true;
    }
    if (pGin == 6 && npcName == "南天王")
    {
        *body = Menu("拿好了，给你两只瞌睡虫。",
                     "收下瞌睡虫。");
        return true;
    }
    if (pGin == 7 && (npcName == "清风" || npcName == "明月"))
    {
        *body = Menu("明月，我.... 我怎么突然觉得好困，呵欠",
                     "把瞌睡虫给道童。");
        return true;
    }
    if (pGin == 8 && npcName == "人参果树")
    {
        *body = Menu("哦，这就是人参果树? ?不愧是地仙之树，枝繁叶茂，仙气萦绕啊。",
                     "用金击子敲一个人参果。");
        return true;
    }
    if (pGin == 9 && npcName == "人参果园土地")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[6] = {
            "啊，是上仙，土地恭迎来迟，上仙恕罪。",
            "土地公你太客气了，我有事请教你呢。",
            "不知上仙有何事找土地老儿呢?",
            "我刚才在这树上敲下一个人参果，但是它竟然钻到土里不见了? ?",
            "这人参果遇土而入，只有用玉石丹盘接住，以金击子敲击才能得下。",
            "哎，对呀，我怎么这么糊涂，居然不用丹盘。嗯，再去试试看。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "再回去摘一次。" : "继续。");
        return true;
    }
    if (pGin == 10 && npcName == "人参果树")
    {
        *body = Menu("好，再试试看，小心用丹盘接着，我敲....",
                     "用丹盘接住人参果。");
        return true;
    }
    if (pGin == 11 && (npcName == "清风" || npcName == "明月"))
    {
        *body = Menu("啊，..... 这是我保管的金击子! ! .....怎么到你那里去了! !",
                     "把金击子／丹盘还回去。");
        return true;
    }
    if (pGin == 12 && npcName == "人参果树")
    {
        const int st = GetNum(rid, kQ13Ginseng, "树战");
        if (st == 0)
            *body = Menu("哼，就是这个破人参果树，居然害得我这么辛苦。好，我就把这树推倒!",
                         "推树（关闭对话后点击人参果树开战）。");
        else if (st == 1)
            *body = Menu("倒! !倒! !倒! !哼，推倒你这破树，看你两个小道童还敢不敢嚣张!",
                         "继续。");
        else
            *body = Menu("哼哼，镇元大仙，你法力通天，他们怕你，我可不怕，就和你比比看!",
                         "再战镇元大仙（关闭对话后点击人参果树开战）。");
        return true;
    }
    if (pGin == 13 && npcName == "袁天罡")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[5] = {
            "啊! ! ! .....你居然推倒了人参果树，真... ..这好大的祸事啊!",
            "哎，这就别说了吧，我是问问你有什么办法医他的树没有? ?",
            "难，难，难，那人参果乃仙木之根，如何医治?没方，没方啊。",
            "那怎么办? ?老头儿，你好歹给我想个招出来。",
            "洛阳的灵兽仙好象统管天下生灵，你去问问他有没法子。",
        };
        if (t < 0) t = 0; if (t > 4) t = 4;
        *body = Menu(kLine[t], t >= 4 ? "我去洛阳找灵兽仙。" : "继续。");
        return true;
    }
    if (pGin == 14 && npcName == "灵兽仙")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[6] = {
            "医治人参果树? ?咳，你怎么闯下这等大祸。",
            "灵兽仙你可有法子吗? ?",
            "那人参果树是地仙之根，我一阶兽仙能有什么法子！",
            "那... .那可如何是好? ?",
            "你且别慌，观音菩萨是大神通之人，为何你去问问他看？",
            "对呀，我这就去找观音姐姐。",
        };
        if (t < 0) t = 0; if (t > 5) t = 5;
        *body = Menu(kLine[t], t >= 5 ? "去找观音姐姐。" : "继续。");
        return true;
    }
    if (pGin == 15 && npcName == "观音姐姐")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[4] = {
            "嗯，这事我已经知道了,这下你可尝到苦头了吧，以后可要切记不得再意气用事。",
            "观音姐姐有办法医治那人参果树吗?",
            "我这净瓶里的甘露，善治得仙树灵苗。你把#R净瓶#W拿去，便可救那人参果树。",
            "啊，是，谨遵观音姐姐教诲。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "拿着净瓶去救树。" : "继续。");
        return true;
    }
    if (pGin == 16 && npcName == "人参果树")
    {
        if (HasItem(rid, "净瓶", 1))
            *body = Menu("观音的净瓶甘露果然神奇，只用三滴，便见人参果树又是青枝绿叶。",
                         "把净瓶用在人参果树上。");
        else
            *body = "请先拿到#G净瓶#W。";
        return true;
    }
    if (pGin == 17 && npcName == "镇元大仙")
    {
        int t = Talk(rid, kQ13Ginseng);
        static const char* kLine[4] = {
            "承蒙辛苦，去请得观音菩萨净瓶甘露，救了我这果树。镇元足感盛情。",
            "哎....算了算了，说起来也是我不对，这里给你赔不是了。",
            "知错能改，善莫大焉，既然你已经治好了果树。镇元甘愿与你结为八拜之交。",
            "太好了，所谓不打不相识，这是我的荣幸。",
        };
        if (t < 0) t = 0; if (t > 3) t = 3;
        *body = Menu(kLine[t], t >= 3 ? "结为八拜之交。" : "继续。");
        return true;
    }
    return false;
}

bool OnNpcMenu(RoleInfo& role, const std::string& npcName,
               const std::string& flag, std::string* chat, std::string* popup,
               TransferReq* xfer)
{
    (void)xfer;
    const long long rid = Rid(role);
    Log("[STORY] menu rid=%lld npc=%s flag=%s soul=%d water=%d sutra=%d\n",
        rid, npcName.c_str(), flag.c_str(), Progress(rid, kQ2Soul),
        Progress(rid, kQ2Water), Progress(rid, kQ2Sutra));

    // 十四称「三打白骨精」优先（李靖/嫦娥/太上老君/猪八戒/老妇人/老头等与旧称同名）
    {
        const int pB = Progress(rid, kQ14Bone);
        if (pB >= 0 && pB <= 23 && flag == "1")
        {
            if (npcName == "五指山土地" && pB == 0)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 3) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 1);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "白骨山土地" && pB == 1)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 6) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 2);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "女子" && pB == 2)
            {
                SetProgress(rid, kQ14Bone, 3);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "老妇人" && pB == 3)
            {
                SetProgress(rid, kQ14Bone, 4);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "老头" && pB == 4)
            {
                SetProgress(rid, kQ14Bone, 5);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "白骨山土地" && pB == 5)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 3) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 6);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "李靖" && pB == 6)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 3) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 7);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "疯牛怪" && pB == 7)
            {
                return true;
            }
            if (npcName == "女子" && pB == 8)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 2) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                return true;
            }
            if (npcName == "老妇人" && pB == 9)
            {
                SetProgress(rid, kQ14Bone, 10);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "老头" && pB == 10)
            {
                SetProgress(rid, kQ14Bone, 11);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "李靖" && pB == 11)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 4) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 12);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "太上老君" && pB == 12)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 2) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 13);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "太上老君" && pB == 13)
            {
                // 对话框已经不给「交出配料」菜单（lua 走 ALT+G 逐件给），这里只做误触发兜底：
                // 两味都在背包才一次收下，并把 寻物 标记一起置上，保持和 ALT+G 路径同一份状态
                if (HasItem(rid, "青月灵草", 1) && HasItem(rid, "火凤之睛", 1) &&
                    TakeItem(rid, "青月灵草", 1) && TakeItem(rid, "火凤之睛", 1))
                {
                    SetNum(rid, kQ14Bone, "寻物_青月灵草", 1);
                    SetNum(rid, kQ14Bone, "寻物_火凤之睛", 1);
                    SetProgress(rid, kQ14Bone, 14);
                    SetTalk(rid, kQ14Bone, 0);
                    ItemStore::AddNamed(rid, "乾坤八卦镜", 1);
                }
                else if (chat) *chat += "#R配料还没凑齐，请带着青月灵草和火凤之睛来。";
                return true;
            }
            if (npcName == "老妇人" && pB == 14)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 1) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                return true;
            }
            if (npcName == "老头" && pB == 15)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 1) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 16);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "太上老君" && pB == 16)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 3) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 17);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "嫦娥" && pB == 17)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 7) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 18);
                SetTalk(rid, kQ14Bone, 0);
                ItemStore::AddNamed(rid, "嫦娥的饰物", 1);
                return true;
            }
            if (npcName == "猪八戒" && pB == 18)
            {
                if (TakeItem(rid, "嫦娥的饰物", 1))
                {
                    SetProgress(rid, kQ14Bone, 19);
                    SetTalk(rid, kQ14Bone, 0);
                    ItemStore::AddNamed(rid, "八戒的情书", 1);
                }
                else if (chat) *chat += "#R请带着嫦娥的饰物来。";
                return true;
            }
            if (npcName == "嫦娥" && pB == 19)
            {
                if (TakeItem(rid, "八戒的情书", 1))
                {
                    SetProgress(rid, kQ14Bone, 20);
                    SetTalk(rid, kQ14Bone, 0);
                }
                else if (chat) *chat += "#R请带着八戒的情书来。";
                return true;
            }
            if (npcName == "老头" && pB == 20)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 2) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                return true;
            }
            if (npcName == "白骨山土地" && pB == 21)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 7) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 22);
                SetTalk(rid, kQ14Bone, 0);
                return true;
            }
            if (npcName == "小白" && pB == 22)
            {
                int t = Talk(rid, kQ14Bone);
                if (t < 6) { SetTalk(rid, kQ14Bone, t + 1); return true; }
                SetProgress(rid, kQ14Bone, 23);
                SetTalk(rid, kQ14Bone, 0);
                ItemStore::AddNamed(rid, "白骨仙的头钗", 1);
                return true;
            }
            if (npcName == "白骨精" && pB == 23)
            {
                return true;
            }
        }
    }

    // 坐骑一「信字当头」优先
    TickMount1(rid);
    {
        const int pM = Progress(rid, kQ15Mount1);
        if (pM >= 0 && pM <= 18 && flag == "1")
        {
            if (npcName == "至尊小宝" && pM == 0)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 1) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 1);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】去斧头帮门口找白衣文士。";
                return true;
            }
            if (npcName == "白衣文士" && pM == 1)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 4) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点白衣文士开战。";
                return true;
            }
            if (npcName == "白衣文士" && pM == 2)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 12) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 3);
                SetTalk(rid, kQ15Mount1, 0);
                SetMount1Wait(rid, 120);
                if (chat) *chat += "#G【坐骑剧情】等他写好书信（约 2 分钟后再来找他）。";
                return true;
            }
            if (npcName == "白衣文士" && pM == 3)
            {
                if (chat) *chat += "#G【坐骑剧情】书信还没写好，过一会儿再来。";
                return true;
            }
            if (npcName == "白衣文士" && pM == 4)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 1) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 5);
                SetTalk(rid, kQ15Mount1, 0);
                ItemStore::AddNamed(rid, "白虎的亲笔书信", 1);
                if (chat) *chat += "#G【坐骑剧情】得到白虎的亲笔书信，送去灵兽村麒麟村长。";
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 5)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 1) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点冰熊守卫开战。";
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 6)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 5) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 7);
                SetTalk(rid, kQ15Mount1, 0);
                SetMount1Wait(rid, 120);
                if (chat) *chat += "#G【坐骑剧情】等他禀报村长（约 2 分钟后再来找他）。";
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 7)
            {
                if (chat) *chat += "#G【坐骑剧情】村长还没传话，过一会儿再来。";
                return true;
            }
            if (npcName == "冰熊守卫" && pM == 8)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 1) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 9);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】去村长屋找麒麟村长。";
                return true;
            }
            if (npcName == "麒麟村长" && pM == 9)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 2) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 10);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】把白虎的亲笔书信交给麒麟村长。";
                return true;
            }
            if (npcName == "麒麟村长" && pM == 10)
            {
                if (TakeItem(rid, "白虎的亲笔书信", 1))
                {
                    SetProgress(rid, kQ15Mount1, 11);
                    SetTalk(rid, kQ15Mount1, 0);
                    if (chat) *chat += "#G【坐骑剧情】书信已交给麒麟村长。";
                }
                else if (chat) *chat += "#R请带着白虎的亲笔书信来。";
                return true;
            }
            if (npcName == "麒麟村长" && pM == 11)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 7) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 12);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】辞别麒麟村长，去北俱芦洲（1174）找赵大、钱二。";
                return true;
            }
            if ((npcName == "赵大" || npcName == "钱二") && pM == 12)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 11) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 13);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】去东海龙宫找东海龙王要避水珠。";
                return true;
            }
            if (npcName == "东海龙王" && pM == 13)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 6) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 14);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】使用夜明珠在龙宫搜寻避水珠。";
                return true;
            }
            if (npcName == "东海龙王" && pM == 14)
            {
                if (chat) *chat += "#G【坐骑剧情】使用夜明珠搜寻避水珠（鱼怪会拦路）。";
                return true;
            }
            if (npcName == "赵大" && pM == 15)
            {
                if (TakeItem(rid, "避水珠", 1))
                {
                    SetProgress(rid, kQ15Mount1, 16);
                    SetTalk(rid, kQ15Mount1, 0);
                    if (chat) *chat += "#G【坐骑剧情】把避水珠交给了赵大。";
                }
                else if (chat) *chat += "#R请先拿到避水珠。";
                return true;
            }
            if ((npcName == "赵大" || npcName == "钱二") && pM == 16)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 6) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                SetProgress(rid, kQ15Mount1, 17);
                SetTalk(rid, kQ15Mount1, 0);
                if (chat) *chat += "#G【坐骑剧情】去洛阳城找贾有钱，见识他的神兵。";
                return true;
            }
            if (npcName == "贾有钱" && pM == 17)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 11) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点贾有钱开战。";
                return true;
            }
            if (npcName == "贾有钱" && pM == 18)
            {
                int t = Talk(rid, kQ15Mount1);
                if (t < 7) { SetTalk(rid, kQ15Mount1, t + 1); return true; }
                ItemStore::AddNamed(rid, "灵兽蛋", 1);
                QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去灵兽村找守护神孵化。";
                QuestStore::DeleteQuest(rid, kQ15Mount1);
                return true;
            }
            if (npcName == "东海龙王" && pM == 14)
            {
                if (chat) *chat += "#G【坐骑剧情】夜明珠照出了避水珠的方位，鱼怪就在龙宫里，点鱼怪开战。";
                return true;
            }
            if (npcName == "鱼怪" && pM == 14)
            {
                if (chat) *chat += "#G【坐骑剧情】点鱼怪开战，夺避水珠。";
                return true;
            }
        }
    }

    // 坐骑二「惩恶扬善」（菜单点击推进；NPC 都是地图固定 NPC）
    {
        const int pM2 = Progress(rid, kQ15Mount2);
        if (pM2 >= 0 && pM2 <= 12 && flag == "1")
        {
            if (npcName == "青龙长老" && pM2 == 0)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 8) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 1);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】去傲来国（1092）找灵兽大仙。";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 1)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 6) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点灵兽大仙开战。";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 2)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 2) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 3);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】去洛阳城（1236）找灵兽仙。";
                return true;
            }
            if (npcName == "灵兽仙" && pM2 == 3)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 13) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 4);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】去狮驼岭（1131）找蛤蟆精夺回羊脂玉净瓶。";
                return true;
            }
            if (npcName == "蛤蟆精" && pM2 == 4)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 8) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点蛤蟆精开战。";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 5)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 4) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 6);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】回洛阳城找灵兽仙理论。";
                return true;
            }
            if (npcName == "灵兽仙" && pM2 == 6)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 5) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 7);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】去御马监（1199）找小马仙要糊涂虫。";
                return true;
            }
            if (npcName == "小马仙" && pM2 == 7)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 2) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                SetProgress(rid, kQ15Mount2, 8);
                SetTalk(rid, kQ15Mount2, 0);
                if (chat) *chat += "#G【坐骑剧情】在御马监找齐五个御马小仙。";
                return true;
            }
            if (IsYumaXian(npcName) && pM2 == 8)
            {
                const bool fresh = Mount2YumaMark(rid, npcName) == 0;
                const int found = Mount2Found(rid);
                if (chat)
                    *chat += fresh ? ("#G【坐骑剧情】找到御马小仙（" + std::to_string(found) + "/5）。")
                                   : "#G【坐骑剧情】这位御马小仙已经找过了。";
                if (found >= 5)
                {
                    SetProgress(rid, kQ15Mount2, 9);
                    SetTalk(rid, kQ15Mount2, 0);
                    if (chat) *chat += "#G【坐骑剧情】五个小仙都找到了，回去找小马仙要糊涂虫。";
                }
                return true;
            }
            if (npcName == "小马仙" && pM2 == 9)
            {
                const std::string err = ItemStore::AddNamed(rid, "糊涂虫", 1);
                if (err.empty())
                {
                    SetProgress(rid, kQ15Mount2, 10);
                    SetTalk(rid, kQ15Mount2, 0);
                    if (chat) *chat += "#G【坐骑剧情】得到了糊涂虫，去傲来国给灵兽大仙用上。";
                }
                else if (chat) *chat += "#Y你的背包满了，无法获得任务物品！";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 10)
            {
                if (TakeItem(rid, "糊涂虫", 1))
                {
                    SetProgress(rid, kQ15Mount2, 11);
                    SetTalk(rid, kQ15Mount2, 0);
                    if (chat) *chat += "#G【坐骑剧情】糊涂虫已经给灵兽大仙用上了。";
                }
                else if (chat) *chat += "#R请先拿到糊涂虫。";
                return true;
            }
            if (npcName == "灵兽大仙" && pM2 == 11)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 3) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】把羊脂玉净瓶交给灵兽村（1374）的青龙长老。";
                SetTalk(rid, kQ15Mount2, 0);
                return true;
            }
            if (npcName == "青龙长老" && pM2 == 11)
            {
                if (TakeItem(rid, "羊脂玉净瓶", 1))
                {
                    SetProgress(rid, kQ15Mount2, 12);
                    SetTalk(rid, kQ15Mount2, 0);
                    if (chat) *chat += "#G【坐骑剧情】羊脂玉净瓶已交给青龙长老。";
                }
                else if (chat) *chat += "#R请带着羊脂玉净瓶来。";
                return true;
            }
            if (npcName == "青龙长老" && pM2 == 12)
            {
                int t = Talk(rid, kQ15Mount2);
                if (t < 4) { SetTalk(rid, kQ15Mount2, t + 1); return true; }
                // 完成：灵兽蛋（参数 2）+ 派发灵兽降世 + 删任务
                const int fs = ItemStore::FindFreeBagSlot(rid);
                if (fs > 0)
                {
                    LuaValue d = LuaValue::Tab();
                    d.Set(U("名称"), LuaValue::Str("灵兽蛋"));
                    d.Set(U("参数"), LuaValue::Num(2));
                    ItemStore::AddItemAt(rid, "灵兽蛋", 1, fs, d);
                }
                QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                QuestStore::DeleteQuest(rid, kQ15Mount2);
                if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去北俱芦洲战斗孵化。";
                return true;
            }
        }
    }

    // 坐骑三「义薄云天」（菜单点击推进；NPC 全是地图固定 NPC）
    {
        const int pM3 = Progress(rid, kQ15Mount3);
        if (pM3 >= 0 && pM3 <= 7 && flag == "1")
        {
            if (npcName == "嬷嬷" && pM3 == 0)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 1) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                SetProgress(rid, kQ15Mount3, 1);
                SetTalk(rid, kQ15Mount3, 0);
                if (chat) *chat += "#G【坐骑剧情】去村里（1371）找白虎长老问问。";
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 1)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 2) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                SetProgress(rid, kQ15Mount3, 2);
                SetTalk(rid, kQ15Mount3, 0);
                if (chat) *chat += "#G【坐骑剧情】去找青龙长老（1374）打听。";
                return true;
            }
            if (npcName == "青龙长老" && pM3 == 2)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 10) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                SetProgress(rid, kQ15Mount3, 3);
                SetTalk(rid, kQ15Mount3, 0);
                if (chat) *chat += "#G【坐骑剧情】去大唐边境（1173）铲除千年巨鳄。";
                return true;
            }
            if (npcName == "千年巨鳄" && pM3 == 3)
            {
                if (chat) *chat += "#G【坐骑剧情】点千年巨鳄开战。";
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 4)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 8) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                SetProgress(rid, kQ15Mount3, 5);
                SetTalk(rid, kQ15Mount3, 0);
                if (chat) *chat += "#G【坐骑剧情】深入凤巢七层（1192）打败无名小妖，救出小白虎的魂魄。";
                return true;
            }
            if (npcName == "无名小妖" && pM3 == 5)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 1) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                if (chat) *chat += "#G【坐骑剧情】点无名小妖开战。";
                return true;
            }
            if (npcName == "白虎长老" && pM3 == 6)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 1) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                SetProgress(rid, kQ15Mount3, 7);
                SetTalk(rid, kQ15Mount3, 0);
                if (chat) *chat += "#G【坐骑剧情】去告诉嬷嬷（1368）好消息。";
                return true;
            }
            if (npcName == "嬷嬷" && pM3 == 7)
            {
                int t = Talk(rid, kQ15Mount3);
                if (t < 1) { SetTalk(rid, kQ15Mount3, t + 1); return true; }
                // 完成：灵兽蛋（参数 3）+ 派发灵兽降世 + 删任务
                const int fs = ItemStore::FindFreeBagSlot(rid);
                if (fs > 0)
                {
                    LuaValue d = LuaValue::Tab();
                    d.Set(U("名称"), LuaValue::Str("灵兽蛋"));
                    d.Set(U("参数"), LuaValue::Num(3));
                    ItemStore::AddItemAt(rid, "灵兽蛋", 1, fs, d);
                }
                QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                QuestStore::DeleteQuest(rid, kQ15Mount3);
                if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去北俱芦洲战斗孵化。";
                return true;
            }
        }
    }

    // 坐骑四「锲而不舍」——菜单推进（Talk = 已显示台词数）
    {
        const int pM4 = Progress(rid, kQ15Mount4);
        if (pM4 >= 0 && pM4 <= 12 && flag == "1")
        {
            const bool isZhuQue = (npcName == "朱雀长老" || npcName == "灵兽朱雀");
            const bool isLuoYang = IsMount4LuoYang(npcName);
            if (npcName == "白虎长老" && pM4 == 0)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 2) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 1);
                SetTalk(rid, kQ15Mount4, 3);
                if (chat) *chat += "#G【坐骑剧情】去凤巢七层（1192）把无名小妖抓回来。";
                return true;
            }
            if (npcName == "无名小妖" && pM4 == 1)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 6) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetTalk(rid, kQ15Mount4, 7);
                if (chat) *chat += "#G【坐骑剧情】点无名小妖开战。";
                return true;
            }
            if (npcName == "白虎长老" && pM4 == 2)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 8) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 3);
                SetTalk(rid, kQ15Mount4, 9);
                if (chat) *chat += "#G【坐骑剧情】去朱雀长老居所（1377）找朱雀长老。";
                return true;
            }
            if (isZhuQue && pM4 == 3)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 13) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 4);
                SetTalk(rid, kQ15Mount4, 14);
                if (chat) *chat += "#G【坐骑剧情】去洛阳城（1236）找被黑风老妖附身的人。";
                return true;
            }
            if (isLuoYang && pM4 == 4)
            {
                SetTalk(rid, kQ15Mount4, 15);
                if (chat) *chat += "#G【坐骑剧情】点此开战。";
                return true;
            }
            if (isZhuQue && pM4 == 5)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 18) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 6);
                SetTalk(rid, kQ15Mount4, 19);
                if (chat) *chat += "#G【坐骑剧情】去老君丹房（1113）找太上老君借天罗。";
                return true;
            }
            if (npcName == "太上老君" && pM4 == 6)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 24) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 7);
                SetTalk(rid, kQ15Mount4, 25);
                if (chat) *chat += "#G【坐骑剧情】去大雁塔三层（1006）找狐狸贝贝拿天罗。";
                return true;
            }
            if (npcName == "狐狸贝贝" && pM4 == 7)
            {
                if (chat) *chat += "#G【坐骑剧情】点狐狸贝贝开战。";
                return true;
            }
            if (isLuoYang && pM4 == 8)
            {
                SetTalk(rid, kQ15Mount4, 27);
                if (chat) *chat += "#G【坐骑剧情】点此开战。";
                return true;
            }
            if (isZhuQue && pM4 == 9)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 30) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetProgress(rid, kQ15Mount4, 10);
                SetTalk(rid, kQ15Mount4, 31);
                if (chat) *chat += "#G【坐骑剧情】去玄空僧房（1043）找玄奘借地网。";
                return true;
            }
            if (npcName == "玄奘" && pM4 == 10)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 35) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                SetTalk(rid, kQ15Mount4, 36);
                if (chat) *chat += "#G【坐骑剧情】点玄奘开战（心魔）。";
                return true;
            }
            if (isLuoYang && pM4 == 11)
            {
                SetTalk(rid, kQ15Mount4, 38);
                if (chat) *chat += "#G【坐骑剧情】点此开战。";
                return true;
            }
            if (isZhuQue && pM4 == 12)
            {
                int t = Talk(rid, kQ15Mount4);
                if (t < 39) { SetTalk(rid, kQ15Mount4, t + 1); return true; }
                // 完成：灵兽蛋（参数 4）+ 派发灵兽降世 + 删任务
                const int fs = ItemStore::FindFreeBagSlot(rid);
                if (fs > 0)
                {
                    LuaValue d = LuaValue::Tab();
                    d.Set(U("名称"), LuaValue::Str("灵兽蛋"));
                    d.Set(U("参数"), LuaValue::Num(4));
                    ItemStore::AddItemAt(rid, "灵兽蛋", 1, fs, d);
                }
                QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                QuestStore::DeleteQuest(rid, kQ15Mount4);
                if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去北俱芦洲战斗孵化。";
                return true;
            }
        }
    }

    // 坐骑五「才智双全」——菜单推进（主任务 + 五个珠子子任务）
    {
        const int pM5 = Progress(rid, kQ15Mount5);
        if (pM5 >= 0 && pM5 <= 3)
        {
            if (npcName == "玄武长老")
            {
                if (pM5 == 0)
                {
                    int t = Talk(rid, kQ15Mount5);
                    if (t < 6) { SetTalk(rid, kQ15Mount5, t + 1); return true; }
                    // lua 添加子任务(玩家)：五个神珠任务并行派发，进度 → 1
                    QuestStore::AddQuest(rid, M5QGold, nullptr, 0);
                    QuestStore::AddQuest(rid, M5QWood, nullptr, 0);
                    QuestStore::AddQuest(rid, M5QSea, nullptr, 0);
                    QuestStore::AddQuest(rid, M5QFire, nullptr, 0);
                    QuestStore::AddQuest(rid, M5QChaos, nullptr, 0);
                    SetProgress(rid, kQ15Mount5, 1);
                    SetTalk(rid, kQ15Mount5, 7);
                    if (chat) *chat += "#G【坐骑剧情】开始找齐五行神珠：金铭(财神)·巨木(镇元大仙)·沧海(东海龙王)·烈焰(黄火牛)·混沌(马面)。";
                    return true;
                }
                if (pM5 == 1)
                {
                    if (!M5HasAllPearls(rid))
                    {
                        if (popup) *popup += "#Y五行神珠还没找齐呢。";
                        return true;
                    }
                    int t = Talk(rid, kQ15Mount5);
                    if (t < 17) { SetTalk(rid, kQ15Mount5, t + 1); return true; }
                    SetProgress(rid, kQ15Mount5, 2);
                    SetTalk(rid, kQ15Mount5, 18);
                    if (chat) *chat += "#G【坐骑剧情】把五行神珠分别交给五虎（一人只认一颗，给错要等 60 秒）。";
                    return true;
                }
                if (pM5 == 3)
                {
                    int t = Talk(rid, kQ15Mount5);
                    if (t < 32) { SetTalk(rid, kQ15Mount5, t + 1); return true; }
                    // 完成：灵兽蛋（参数 5）+ 派发灵兽降世 + 删任务
                    const int fs = ItemStore::FindFreeBagSlot(rid);
                    if (fs > 0)
                    {
                        LuaValue d = LuaValue::Tab();
                        d.Set(U("名称"), LuaValue::Str("灵兽蛋"));
                        d.Set(U("参数"), LuaValue::Num(5));
                        ItemStore::AddItemAt(rid, "灵兽蛋", 1, fs, d);
                    }
                    QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                    QuestStore::DeleteQuest(rid, kQ15Mount5);
                    if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去北俱芦洲战斗孵化。";
                    return true;
                }
            }

            // 五虎收珠：flag 是菜单编号 1..5（对应 kM5Pearls），99 视为离开
            const int ti = M5TigerIdx(npcName);
            if (ti >= 0 && pM5 == 2)
            {
                if (flag == "99" || flag.empty()) return true;
                const int j = (int)(flag[0] - '1');
                if (j < 0 || j > 4) return true;
                // lua 检查操作时间：给错后 60 秒内不能再试
                const long long op = M5OpTime(rid);
                if (op > 0 && op + 60 >= NowSec())
                {
                    if (popup) *popup += "#Y你刚刚给错了，休息一会儿再来尝试吧！";
                    return true;
                }
                if (M5TigerGiven(rid, ti))
                {
                    if (popup) *popup += std::string("#G我已经收下") + kM5Accept[ti] + "了，别再多给了。";
                    return true;
                }
                const std::string pearl = kM5Pearls[j];
                if (!HasItem(rid, pearl, 1))
                {
                    if (popup) *popup += std::string("#Y你身上没有") + pearl + "。";
                    return true;
                }
                if (pearl == kM5Accept[ti])
                {
                    TakeItem(rid, pearl, 1);
                    M5SetTigerGiven(rid, ti);
                    bool allGiven = true;
                    for (int i = 0; i < 5; ++i) if (!M5TigerGiven(rid, i)) allGiven = false;
                    if (allGiven)
                    {
                        SetProgress(rid, kQ15Mount5, 3);
                        SetTalk(rid, kQ15Mount5, 26);
                        if (popup) *popup += std::string("#G") + kM5[25];
                        if (chat) *chat += "#G【坐骑剧情】五颗神珠全部给对了，去找玄武长老。";
                    }
                    else
                    {
                        SetTalk(rid, kQ15Mount5, 19);
                        if (popup) *popup += std::string("#G") + kM5[18];
                    }
                }
                else
                {
                    M5SetOpTime(rid, NowSec());
                    SetTalk(rid, kQ15Mount5, 20);
                    if (popup) *popup += std::string("#R") + kM5[19];
                    if (chat) *chat += "#Y给错了，60 秒内不能再试。";
                }
                return true;
            }
        }
    }

    // ==================== 坐骑六「勇往直前」菜单 ====================
    {
        const int pM6 = Progress(rid, kQ15Mount6);
        if (pM6 >= 0 && pM6 <= 7)
        {
            if (npcName == "凤姑娘" && pM6 == 0)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 3) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                SetProgress(rid, kQ15Mount6, 1);
                SetTalk(rid, kQ15Mount6, 4);
                if (chat) *chat += "#G【坐骑剧情】去大唐边境·四圣庄找罗小蚨捎口信。";
                return true;
            }
            if (npcName == "罗小蚨" && pM6 == 1)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 14) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                if (chat) *chat += "#Y【坐骑剧情】关闭对话后点击罗小蚨开战（梦魇一战，死了也无妨）。";
                return true;
            }
            if (npcName == "麒麟村长" && pM6 == 2)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 24) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                SetProgress(rid, kQ15Mount6, 3);
                SetTalk(rid, kQ15Mount6, 25);
                if (chat) *chat += "#G【坐骑剧情】回四圣庄找罗小蚨，与梦魇再战（撑过十个回合）。";
                return true;
            }
            if (npcName == "罗小蚨" && pM6 == 3)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 32) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                if (chat) *chat += "#Y【坐骑剧情】关闭对话后点击罗小蚨开战（梦魇二战，撑过十个回合）。";
                return true;
            }
            if (npcName == "麒麟村长" && pM6 == 4)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 38) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                SetProgress(rid, kQ15Mount6, 5);
                SetTalk(rid, kQ15Mount6, 39);
                if (chat) *chat += "#G【坐骑剧情】去西牛贺洲·长寿村找南极仙翁。";
                return true;
            }
            if (npcName == "南极仙翁" && pM6 == 5)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 42) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                SetProgress(rid, kQ15Mount6, 6);
                SetTalk(rid, kQ15Mount6, 43);
                if (chat) *chat += "#G【坐骑剧情】得到了南极仙翁的祈祷，回四圣庄找罗小蚨决一死战。";
                return true;
            }
            if (npcName == "罗小蚨" && pM6 == 6)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 60) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                if (chat) *chat += "#Y【坐骑剧情】关闭对话后点击罗小蚨开战（梦魇三战，必须取胜）。";
                return true;
            }
            if (npcName == "麒麟村长" && pM6 == 7)
            {
                int t = Talk(rid, kQ15Mount6);
                if (t < 64) { SetTalk(rid, kQ15Mount6, t + 1); return true; }
                // 完成：灵兽蛋（参数 6）+ 派发灵兽降世 + 删任务
                const int fs = ItemStore::FindFreeBagSlot(rid);
                if (fs > 0)
                {
                    LuaValue d = LuaValue::Tab();
                    d.Set(U("名称"), LuaValue::Str("灵兽蛋"));
                    d.Set(U("参数"), LuaValue::Num(6));
                    ItemStore::AddItemAt(rid, "灵兽蛋", 1, fs, d);
                }
                QuestStore::AddQuest(rid, kQ15Spirit, nullptr, 0);
                QuestStore::DeleteQuest(rid, kQ15Mount6);
                if (chat) *chat += "#G【坐骑剧情】得到灵兽蛋，去北俱芦洲战斗孵化。";
                return true;
            }
        }
    }

    // 坐骑五子任务：金铭神珠（财神 → 幽冥地鬼：给钱 / 打劫）
    {
        const int qG = Progress(rid, M5QGold);
        if (npcName == "财神" && qG == 0)
        {
            int t = Talk(rid, M5QGold);
            if (t < 6) { SetTalk(rid, M5QGold, t + 1); return true; }
            SetProgress(rid, M5QGold, 1);
            SetTalk(rid, M5QGold, 7);
            if (chat) *chat += "#G【坐骑剧情】去北俱芦洲找幽冥地鬼要回金铭神珠。";
            return true;
        }
        if (npcName == "幽冥地鬼" && qG == 1)
        {
            int t = Talk(rid, M5QGold);
            if (t < 8) { SetTalk(rid, M5QGold, 9); return true; }
            if (t == 8) { SetTalk(rid, M5QGold, 9); return true; }
            // t == 9 → 菜单
            if (flag == "1")
            {
                SetNum(rid, M5QGold, "打劫", 1);
                if (chat) *chat += "#G【坐骑剧情】点幽冥地鬼开战（打劫）。";
                return true;
            }
            if (flag == "2")
            {
                if (M5TakeSilver(rid, 1000000))
                {
                    M5GivePearl(rid, M5QGold, "金铭神珠", chat);
                }
                else if (popup) *popup += "#Y坑谁呢，你有这么多钱吗？";
                return true;
            }
            return true;
        }
    }
    // 巨木神珠（镇元大仙 → 王母娘娘 → 桃花仙 → 花苗）
    {
        const int qW = Progress(rid, M5QWood);
        if (npcName == "镇元大仙" && qW == 0)
        {
            int t = Talk(rid, M5QWood);
            if (t < 6) { SetTalk(rid, M5QWood, t + 1); return true; }
            SetProgress(rid, M5QWood, 1);
            SetTalk(rid, M5QWood, 7);
            if (chat) *chat += "#G【坐骑剧情】去蟠桃园找王母娘娘。";
            return true;
        }
        if (npcName == "王母娘娘" && qW == 1)
        {
            int t = Talk(rid, M5QWood);
            if (t < 10) { SetTalk(rid, M5QWood, t + 1); return true; }
            SetProgress(rid, M5QWood, 2);
            SetTalk(rid, M5QWood, 11);
            if (chat) *chat += "#G【坐骑剧情】去蟠桃园后找桃花仙要巨木神珠。";
            return true;
        }
        if (npcName == "桃花仙" && qW == 2)
        {
            int t = Talk(rid, M5QWood);
            if (t < 16) { SetTalk(rid, M5QWood, t + 1); return true; }
            // lua 开始种花苗：进度 3，花苗{成长=0,时间=0}，随机一个当前需求状态
            SetProgress(rid, M5QWood, 3);
            SetNum(rid, M5QWood, "花苗成长", 0);
            SetNum(rid, M5QWood, "花苗状态", 1 + (int)(NowSec() % 3));
            SetNum(rid, M5QWood, "花苗时间", (int)NowSec());
            SetTalk(rid, M5QWood, 17);
            if (chat) *chat += "#G【坐骑剧情】去照顾旁边的花苗（浇水/施肥/除虫，每 60 秒要照顾一次，共 6 次）。";
            return true;
        }
        if (npcName == "桃花仙" && qW == 4)
        {
            // 失败重来：进度回 2，对话进度 12，重新开始种
            SetProgress(rid, M5QWood, 3);
            SetNum(rid, M5QWood, "花苗成长", 0);
            SetNum(rid, M5QWood, "花苗状态", 1 + (int)(NowSec() % 3));
            SetNum(rid, M5QWood, "花苗时间", (int)NowSec());
            SetTalk(rid, M5QWood, 12);
            if (chat) *chat += "#G【坐骑剧情】又种了一株花苗，去照顾它。";
            return true;
        }
        if (npcName == "桃花仙" && qW == 5)
        {
            SetTalk(rid, M5QWood, 18);
            M5GivePearl(rid, M5QWood, "巨木神珠", chat);
            return true;
        }
        if (npcName == "花苗" && qW == 3)
        {
            const int st = GetNum(rid, M5QWood, "花苗状态");
            if (st <= 0) return true;
            // lua 操作时间：照顾一次后 10 秒冷却
            const long long op = (long long)GetNum(rid, M5QWood, "花苗冷却");
            const bool fast = std::getenv("GDXY2_M5FAST") != nullptr;   // 自检：跳过 10 秒冷却/60 秒枯萎
            if (!fast && op > 0 && op + 10 > NowSec())
            {
                if (popup) *popup += "#Y你刚刚已经照顾过了，过一会儿再来。";
                return true;
            }
            const long long t0 = (long long)GetNum(rid, M5QWood, "花苗时间");
            if (!fast && t0 > 0 && NowSec() - t0 > 60)
            {
                SetProgress(rid, M5QWood, 4);
                SetNum(rid, M5QWood, "花苗状态", 0);
                SetNum(rid, M5QWood, "花苗时间", 0);
                if (popup) *popup += "#R由于你的没有很好的照顾花苗，花苗枯萎了。";
                return true;
            }
            const int pick = atoi(flag.c_str());
            SetNum(rid, M5QWood, "花苗冷却", (int)NowSec());
            if (pick == st)
            {
                int grow = GetNum(rid, M5QWood, "花苗成长") + 1;
                SetNum(rid, M5QWood, "花苗成长", grow);
                if (grow >= 6)
                {
                    SetProgress(rid, M5QWood, 5);
                    SetNum(rid, M5QWood, "花苗状态", 0);
                    if (popup) *popup += "#Y终于经过你的精心照顾，你终于种成了桃花。去找桃花仙要巨木神珠吧。";
                }
                else
                {
                    SetNum(rid, M5QWood, "花苗状态", 1 + (int)(NowSec() % 3));
                    SetNum(rid, M5QWood, "花苗时间", (int)NowSec());
                    if (popup) *popup += "#Y幼苗得到你的照顾，慢慢的成长着…（" + std::to_string(grow) + "/6）";
                }
            }
            else
            {
                const char* bad = pick == 1 ? "浇水" : (pick == 2 ? "施肥" : "除虫");
                if (popup) *popup += std::string("#Y你的花苗并不需要") + bad + "。";
            }
            return true;
        }
    }
    // 沧海神珠（东海龙王：一路台词到 21 直接得珠）
    {
        const int qS = Progress(rid, M5QSea);
        if (qS == 0 && npcName == "东海龙王")
        {
            int t = Talk(rid, M5QSea);
            if (t < 20) { SetTalk(rid, M5QSea, t + 1); return true; }
            SetTalk(rid, M5QSea, 21);
            M5GivePearl(rid, M5QSea, "沧海神珠", chat);
            return true;
        }
    }
    // 烈焰神珠（黄火牛：10 万两买情报 → 白骨山暗雷）
    {
        const int qF = Progress(rid, M5QFire);
        if (npcName == "黄火牛" && qF == 0)
        {
            int t = Talk(rid, M5QFire);
            if (t < 3) { SetTalk(rid, M5QFire, t + 1); return true; }
            SetProgress(rid, M5QFire, 1);
            SetTalk(rid, M5QFire, 4);
            if (chat) *chat += "#G【坐骑剧情】黄火牛要 100000 两银子才肯说情报。";
            return true;
        }
        if (npcName == "黄火牛" && qF == 1)
        {
            if (flag == "1")
            {
                if (M5TakeSilver(rid, 100000))
                {
                    SetProgress(rid, M5QFire, 2);
                    SetTalk(rid, M5QFire, 5);
                    if (chat) *chat += "#G【坐骑剧情】去白骨山（1300）找暗雷里的赤焰妖。";
                }
                else if (popup) *popup += "#Y坑谁呢，你有这么多钱吗？";
                return true;
            }
            return true;
        }
    }
    // 混沌神珠（马面 → 绝地魔 开战）
    {
        const int qC = Progress(rid, M5QChaos);
        if (npcName == "马面" && qC == 0)
        {
            int t = Talk(rid, M5QChaos);
            if (t < 2) { SetTalk(rid, M5QChaos, t + 1); return true; }
            SetProgress(rid, M5QChaos, 1);
            SetTalk(rid, M5QChaos, 3);
            if (chat) *chat += "#G【坐骑剧情】去地狱迷宫2层找绝地魔夺回混沌神珠。";
            return true;
        }
        if (npcName == "绝地魔" && qC == 1)
        {
            int t = Talk(rid, M5QChaos);
            if (t < 5) { SetTalk(rid, M5QChaos, t + 1); return true; }
            SetTalk(rid, M5QChaos, 6);
            if (chat) *chat += "#G【坐骑剧情】点绝地魔开战。";
            return true;
        }
    }

    if (Progress(rid, kQ11Treasure) == 3 && flag == "1" && IsNineImmortal(npcName))
    {
        const int done = MarkNineImmortal(rid, npcName);
        if (done >= 9)
        {
            SetProgress(rid, kQ11Treasure, 4);
        }
        return true;
    }

    // 空慈方丈：十二称度亡经优先（二称 pSutra==0 会抢）
    if (Progress(rid, kQ12DuWang) == 4 && npcName == "空慈方丈" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 5) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        return true;
    }

    if (QuestStore::HasQuest(rid, kClaim) && IsClaimNpc((int)role.DBNum("种族"), npcName))
    {
        if (flag == "1")
        {
            LuaValue d; QuestStore::ReadData(rid, kClaim, &d);
            const int cw = (int)d[U("cw")].AsNum();
            bool isNew = false; std::string err;
            AddTitle(role, TitleOf((int)role.DBNum("种族"), cw), &isNew, &err);
            std::string saveErr;
            RoleSaveData(role, &saveErr);
            // lua 领取称谓: cw==1 领完「武林新丁」→ 生成二称三个任务
            if (cw == 1)
            {
                const char* q2[3] = { kQ2Soul, kQ2Water, kQ2Sutra };
                for (int i = 0; i < 3; ++i)
                    QuestStore::AddQuest(rid, q2[i], nullptr, 0);
                SetGuideFlag(rid, U("二称_已派发"));
            }
            else if (cw == 2)
            {
                const char* q3[4] = { kQ3Spring, kQ3Bandit, kQ3Pearl, kQ3Dew };
                for (int i = 0; i < 4; ++i)
                    QuestStore::AddQuest(rid, q3[i], nullptr, 0);
                SetGuideFlag(rid, U("三称_已派发"));
            }
            else if (cw == 3)
            {
                const char* q4[4] = { kQ4Army, kQ4Shard, kQ4Soul, kQ4Pig };
                for (int i = 0; i < 4; ++i)
                    QuestStore::AddQuest(rid, q4[i], nullptr, 0);
                SetGuideFlag(rid, U("四称_已派发"));
            }
            else if (cw == 4)
            {
                const char* q5[3] = { kQ5Dish, kQ5Wine, kQ5Zixia };
                for (int i = 0; i < 3; ++i)
                    QuestStore::AddQuest(rid, q5[i], nullptr, 0);
                SetGuideFlag(rid, U("五称_已派发"));
            }
            else if (cw == 5)
            {
                const char* q6[4] = { kQ6Fate, kQ6Laozun, kQ6Love, kQ6Corpse };
                for (int i = 0; i < 4; ++i)
                    QuestStore::AddQuest(rid, q6[i], nullptr, 0);
                SetGuideFlag(rid, U("六称_已派发"));
            }
            else if (cw == 6)
            {
                const char* q7[2] = { kQ7Whip, kQ7Tang };
                for (int i = 0; i < 2; ++i)
                    QuestStore::AddQuest(rid, q7[i], nullptr, 0);
                SetGuideFlag(rid, U("七称_已派发"));
            }
            else if (cw == 7)
            {
                const char* q8[2] = { kQ8Sutra, kQ8Past };
                for (int i = 0; i < 2; ++i)
                    QuestStore::AddQuest(rid, q8[i], nullptr, 0);
                SetGuideFlag(rid, U("八称_已派发"));
            }
            else if (cw == 8)
            {
                // lua 领取称谓.lua：八称除了派发九称三个任务，还发一套 60 级装备 + 魔龙之心
                GrantTitle8Gifts(role, rid);
                const char* q9[3] = { kQ9Tiger, kQ9Wukong, kQ9Mountain };
                for (int i = 0; i < 3; ++i)
                    QuestStore::AddQuest(rid, q9[i], nullptr, 0);
                SetGuideFlag(rid, U("九称_已派发"));
            }
            else if (cw == 9)
            {
                QuestStore::AddQuest(rid, kQ10Nine, nullptr, 0);
                SetGuideFlag(rid, U("十称_已派发"));
            }
            else if (cw == 10)
            {
                const char* q11[3] = { kQ11Treasure, kQ11Bell, kQ11Samurai };
                for (int i = 0; i < 3; ++i)
                    QuestStore::AddQuest(rid, q11[i], nullptr, 0);
                SetGuideFlag(rid, U("十一称_已派发"));
            }
            else if (cw == 11)
            {
                const char* q12[3] = { kQ12DuWang, kQ12Xuanzang, kQ12Four };
                for (int i = 0; i < 3; ++i)
                    QuestStore::AddQuest(rid, q12[i], nullptr, 0);
                SetGuideFlag(rid, U("十二称_已派发"));
            }
            else if (cw == 12)
            {
                QuestStore::AddQuest(rid, kQ13Road, nullptr, 0);
                QuestStore::AddQuest(rid, kQ13Ginseng, nullptr, 0);
                SetGuideFlag(rid, U("十三称_已派发"));
            }
            else if (cw == 13)
            {
                QuestStore::AddQuest(rid, kQ14Bone, nullptr, 0);
                SetGuideFlag(rid, U("十四称_已派发"));
            }
            QuestStore::DeleteQuest(rid, kClaim);
            if (chat) *chat += std::string("#Y恭喜你获得了一个新的称谓：") + TitleOf((int)role.DBNum("种族"), cw);
            if (popup) *popup += std::string("#Y恭喜你获得了一个新的称谓：") + TitleOf((int)role.DBNum("种族"), cw);
            return true;
        }
        if (flag == "99") return true;
    }

    const int pFly = Progress(rid, kQFly);
    if (pFly == 0 && npcName == "杜老板" && flag == "1")
    {
        SetProgress(rid, kQFly, 1);
        return true;
    }
    if (pFly == 2 && npcName == "杜老板" && flag == "1")
    {
        FinishQuest(role, rid, kQFly, U("一称_飞贼"), 3000, 15, nullptr, chat, popup);
        return true;
    }

    const int pGhost = Progress(rid, kQGhost);
    if (npcName == "袁天罡" && pGhost >= 0 && flag == "1" && !GinActive(rid))
    {
        if (pGhost == 0)
        {
            int t = Talk(rid, kQGhost);
            if (t == 0) { SetTalk(rid, kQGhost, 1); return true; }
            SetProgress(rid, kQGhost, 1);
            SetTalk(rid, kQGhost, 0);
            return true;
        }
        if (pGhost == 1)
        {
            if (TakeItem(rid, "八角莲叶", 1))
            {
                SetProgress(rid, kQGhost, 2);
                SetTalk(rid, kQGhost, 0);
            }
            else if (chat) *chat += "#R你身上没有八角莲叶。";
            return true;
        }
        if (pGhost == 3)
        {
            int t = Talk(rid, kQGhost);
            if (t == 0) { SetTalk(rid, kQGhost, 1); return true; }
            if (t == 1) { SetTalk(rid, kQGhost, 2); return true; }
            FinishQuest(role, rid, kQGhost, U("一称_食婴鬼"), 10000, 50, nullptr, chat, popup);
            return true;
        }
    }

    const int pHand = Progress(rid, kQHand);
    if (npcName == "程夫人" && pHand >= 0 && flag == "1")
    {
        if (pHand == 0)
        {
            int t = Talk(rid, kQHand);
            if (t == 0) { SetTalk(rid, kQHand, 1); return true; }
            if (t == 1) { SetTalk(rid, kQHand, 2); return true; }
            SetProgress(rid, kQHand, 1);
            SetTalk(rid, kQHand, 0);
            return true;
        }
        if (pHand == 2)
        {
            FinishQuest(role, rid, kQHand, U("一称_手下"), 5000, 25, nullptr, chat, popup);
            return true;
        }
    }

    const int pChild = Progress(rid, kQChild);
    if (npcName == "魏征" && pChild >= 0 && flag == "1")
    {
        if (pChild == 0)
        {
            int t = Talk(rid, kQChild);
            if (t == 0) { SetTalk(rid, kQChild, 1); return true; }
            if (t == 1) { SetTalk(rid, kQChild, 2); return true; }
            SetProgress(rid, kQChild, 1);
            SetTalk(rid, kQChild, 0);
            return true;
        }
        if (pChild == 2)
        {
            FinishQuest(role, rid, kQChild, U("一称_小孩"), 0, 10, "千年寒铁", chat, popup);
            return true;
        }
    }
    if (npcName == "高统领" && pChild == 1 && flag == "1")
    {
        int t = Talk(rid, kQChild);
        if (t >= 0 && t < 4) { SetTalk(rid, kQChild, t + 1); return true; }
        SetProgress(rid, kQChild, 2);
        SetTalk(rid, kQChild, 0);
        return true;
    }

    // ---------------- 二称：定魂珠 ----------------
    const int pSoul = Progress(rid, kQ2Soul);
    if (pSoul >= 0 && npcName == "魏征" && flag == "1")
    {
        if (pSoul == 0)
        {
            int t = Talk(rid, kQ2Soul);
            if (t >= 0 && t <= 2) { SetTalk(rid, kQ2Soul, t + 1); return true; }
            SetProgress(rid, kQ2Soul, 1);
            SetTalk(rid, kQ2Soul, 0);
            return true;
        }
        if (pSoul == 2)
        {
            FinishQuest2(role, rid, kQ2Soul, U("二称_定魂珠"), 0, 60, "神行靴", chat, popup);
            return true;
        }
    }

    // ---------------- 二称：水陆大会 ----------------
    const int pWater = Progress(rid, kQ2Water);
    if (pWater >= 0 && npcName == "袁天罡" && flag == "1" && !GinActive(rid))
    {
        if (pWater == 0)
        {
            int t = Talk(rid, kQ2Water);
            if (t >= 0 && t < 5) { SetTalk(rid, kQ2Water, t + 1); return true; }
            SetProgress(rid, kQ2Water, 1);
            SetTalk(rid, kQ2Water, 0);
            return true;
        }
        if (pWater == 2)
        {
            FinishQuest2(role, rid, kQ2Water, U("二称_水陆"), 0, 30, nullptr, chat, popup);
            return true;
        }
    }
    if (pWater == 1 && npcName == "玄奘" && flag == "1")
    {
        SetProgress(rid, kQ2Water, 2);
        SetTalk(rid, kQ2Water, 0);
        return true;
    }

    // ---------------- 二称：般若多罗密心经 ----------------
    const int pSutra = Progress(rid, kQ2Sutra);
    if (pSutra >= 0 && npcName == "空慈方丈" && flag == "1")
    {
        if (pSutra == 0)
        {
            int t = Talk(rid, kQ2Sutra);
            if (t >= 0 && t < 6) { SetTalk(rid, kQ2Sutra, t + 1); return true; }
            SetProgress(rid, kQ2Sutra, 1);
            SetTalk(rid, kQ2Sutra, 0);
            return true;
        }
    }
    if (pSutra == 1 && npcName == "秦广王" && flag == "1")
    {
        int t = Talk(rid, kQ2Sutra);
        if (t >= 0 && t < 4) { SetTalk(rid, kQ2Sutra, t + 1); return true; }
        SetProgress(rid, kQ2Sutra, 2);
        SetTalk(rid, kQ2Sutra, 0);
        return true;
    }
    if (pSutra == 2 && npcName == "晦明禅师" && flag == "1")
    {
        int t = Talk(rid, kQ2Sutra);
        if (t >= 0 && t < 3) { SetTalk(rid, kQ2Sutra, t + 1); return true; }
        SetProgress(rid, kQ2Sutra, 3);
        SetTalk(rid, kQ2Sutra, 0);
        return true;
    }
    if (pSutra == 4 && npcName == "秦广王" && flag == "1")
    {
        if (TakeItem(rid, "般若多罗密心经", 1))
        {
            FinishQuest2(role, rid, kQ2Sutra, U("二称_心经"), 0, 120, nullptr, chat, popup);
            if (chat) *chat += "#G你将般若多罗密心经交给了秦广王。";
        }
        else if (chat) *chat += "#R你身上没有般若多罗密心经。";
        return true;
    }

    // ---------------- 三称：春三十娘 ----------------
    const int pSpring = Progress(rid, kQ3Spring);
    if (pSpring == 0 && npcName == "至尊小宝" && flag == "1")
    {
        int t = Talk(rid, kQ3Spring);
        if (t >= 0 && t < 3) { SetTalk(rid, kQ3Spring, t + 1); return true; }
        SetProgress(rid, kQ3Spring, 1);
        SetTalk(rid, kQ3Spring, 0);
        return true;
    }
    if (pSpring == 1 && npcName == "春三十娘" && flag == "1")
    {
        int t = Talk(rid, kQ3Spring);
        if (t >= 0 && t < 4) { SetTalk(rid, kQ3Spring, t + 1); return true; }
        return true;
    }
    if (pSpring == 2 && npcName == "至尊小宝" && flag == "1")
    {
        int t = Talk(rid, kQ3Spring);
        if (t == 0) { SetTalk(rid, kQ3Spring, 1); return true; }
        FinishQuest3(role, rid, kQ3Spring, U("三称_春三十娘"), 0, 300, nullptr, nullptr, chat, popup);
        return true;
    }

    // ---------------- 三称：山贼之灵 ----------------
    const int pBandit = Progress(rid, kQ3Bandit);
    if (pBandit == 0 && npcName == "二当家" && flag == "1")
    {
        int t = Talk(rid, kQ3Bandit);
        if (t == 0) { SetTalk(rid, kQ3Bandit, 1); return true; }
        SetProgress(rid, kQ3Bandit, 1);
        SetTalk(rid, kQ3Bandit, 0);
        return true;
    }
    if (pBandit == 2 && npcName == "二当家" && flag == "1")
    {
        FinishQuest3(role, rid, kQ3Bandit, U("三称_山贼"), 0, 10, nullptr,
                     "斧头帮小虾米", chat, popup);
        return true;
    }

    // ---------------- 三称：夜光珠 ----------------
    const int pPearl = Progress(rid, kQ3Pearl);
    if (pPearl == 0 && npcName == "晶晶姑娘" && flag == "1")
    {
        int t = Talk(rid, kQ3Pearl);
        if (t == 0) { SetTalk(rid, kQ3Pearl, 1); return true; }
        SetProgress(rid, kQ3Pearl, 1);
        SetTalk(rid, kQ3Pearl, 0);
        return true;
    }
    if (pPearl == 2 && npcName == "晶晶姑娘" && flag == "1")
    {
        int t = Talk(rid, kQ3Pearl);
        if (t >= 0 && t < 3) { SetTalk(rid, kQ3Pearl, t + 1); return true; }
        SetProgress(rid, kQ3Pearl, 3);
        SetTalk(rid, kQ3Pearl, 0);
        return true;
    }
    if (pPearl == 3 && npcName == "至尊小宝" && flag == "1")
    {
        if (TakeItem(rid, "夜光珠", 1))
        {
            FinishQuest3(role, rid, kQ3Pearl, U("三称_夜光珠"), 0, 90, nullptr, nullptr, chat, popup);
        }
        else if (chat) *chat += "#R你身上没有夜光珠。";
        return true;
    }

    // ---------------- 三称：羊脂仙露 ----------------
    const int pDew = Progress(rid, kQ3Dew);
    if (pDew == 0 && npcName == "三当家" && flag == "1")
    {
        int t = Talk(rid, kQ3Dew);
        if (t == 0) { SetTalk(rid, kQ3Dew, 1); return true; }
        SetProgress(rid, kQ3Dew, 1);
        SetTalk(rid, kQ3Dew, 0);
        return true;
    }
    if (pDew == 1 && npcName == "三当家" && flag == "1")
    {
        if (TakeItem(rid, "羊脂仙露", 1))
        {
            FinishQuest3(role, rid, kQ3Dew, U("三称_仙露"), 200, 60, nullptr, nullptr, chat, popup);
        }
        else if (chat) *chat += "#R你身上没有羊脂仙露。";
        return true;
    }
    // ---------------- 四称：加入天兵 ----------------
    const int pArmy = Progress(rid, kQ4Army);
    if (pArmy == 0 && npcName == "玉皇大帝" && flag == "1" && !QuestStore::HasQuest(rid, kQ9Wukong))
    {
        int t = Talk(rid, kQ4Army);
        if (t < 2) { SetTalk(rid, kQ4Army, t + 1); return true; }
        SetProgress(rid, kQ4Army, 1);
        SetTalk(rid, kQ4Army, 0);
        return true;
    }
    if (pArmy == 1 && npcName == "李靖" && flag == "1")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { SetTalk(rid, kQ4Army, 1); return true; }
        SetProgress(rid, kQ4Army, 2);
        SetTalk(rid, kQ4Army, 0);
        SetNum(rid, kQ4Army, "哪吒", 0);
        SetNum(rid, kQ4Army, "杨戬", 0);
        return true;
    }
    if (pArmy == 2 && npcName == "哪吒" && flag == "1" && GetNum(rid, kQ4Army, "哪吒") == 0)
    {
        int t = Talk(rid, kQ4Army);
        if (t < 2) { SetTalk(rid, kQ4Army, t + 1); return true; }
        return true;
    }
    if (pArmy == 2 && npcName == "二郎神" && flag == "1" && GetNum(rid, kQ4Army, "杨戬") == 0)
    {
        int t = Talk(rid, kQ4Army);
        if (t < 2) { SetTalk(rid, kQ4Army, t + 1); return true; }
        return true;
    }
    if (pArmy == 3 && npcName == "李靖" && flag == "1")
    {
        int t = Talk(rid, kQ4Army);
        if (t == 0) { SetTalk(rid, kQ4Army, 1); return true; }
        SetProgress(rid, kQ4Army, 4);
        SetTalk(rid, kQ4Army, 0);
        return true;
    }
    if (pArmy == 4 && npcName == "牛魔王" && flag == "1")
    {
        int t = Talk(rid, kQ4Army);
        if (t < 2) { SetTalk(rid, kQ4Army, t + 1); return true; }
        return true;
    }
    if (pArmy == 5 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ4Army);
        if (t < 2) { SetTalk(rid, kQ4Army, t + 1); return true; }
        SetProgress(rid, kQ4Army, 6);
        SetTalk(rid, kQ4Army, 0);
        return true;
    }
    if (pArmy == 6 && npcName == "李靖" && flag == "1")
    {
        FinishQuest4(role, rid, kQ4Army, U("四称_天兵"), 8000, 500, nullptr,
                     "雷霆天兵", chat, popup);
        return true;
    }

    // ---------------- 四称：四琉璃碎片 ----------------
    const int pShard = Progress(rid, kQ4Shard);
    if (pShard == 0 && npcName == "王母娘娘" && flag == "1")
    {
        int t = Talk(rid, kQ4Shard);
        if (t < 4) { SetTalk(rid, kQ4Shard, t + 1); return true; }
        SetProgress(rid, kQ4Shard, 1);
        SetTalk(rid, kQ4Shard, 0);
        return true;
    }
    if (pShard == 1 && npcName == "袁天罡" && flag == "1" && GetNum(rid, kQ4Shard, "袁") == 0 && !GinActive(rid))
    {
        ItemStore::AddNamed(rid, "琉璃盏碎片", 1);
        SetNum(rid, kQ4Shard, "袁", 1);
        if (chat) *chat += "#G获得琉璃盏碎片。";
        return true;
    }
    if (pShard == 1 && npcName == "转轮王" && flag == "1" && GetNum(rid, kQ4Shard, "转轮") == 0)
    {
        ItemStore::AddNamed(rid, "琉璃盏碎片", 1);
        SetNum(rid, kQ4Shard, "转轮", 1);
        if (chat) *chat += "#G获得琉璃盏碎片。";
        return true;
    }
    if (pShard == 1 && npcName == "天寿老人" && flag == "1")
    {
        int n = GetNum(rid, kQ4Shard, "天寿");
        if (n < 3)
        {
            if (!SpendSilver(rid, 2000)) { if (chat) *chat += "#R银子不足2000两。"; return true; }
            n++;
            SetNum(rid, kQ4Shard, "天寿", n);
            if (chat) *chat += "#G你给了天寿老人2000两银子。";
            if (n == 3) { ItemStore::AddNamed(rid, "琉璃盏碎片", 1); if (chat) *chat += "#G获得琉璃盏碎片。"; }
        }
        return true;
    }
    if (pShard == 1 && npcName == "沙和尚" && flag == "1" && GetNum(rid, kQ4Shard, "沙僧") == 0)
    {
        return true;
    }
    if (pShard == 2 && npcName == "王母娘娘" && flag == "1")
    {
        if (TakeItem(rid, "琉璃盏碎片", 4))
            FinishQuest4(role, rid, kQ4Shard, U("四称_琉璃"), 0, 250, nullptr,
                         "瑶池御林军", chat, popup);
        else if (chat) *chat += "#R你身上没有4片琉璃盏碎片。";
        return true;
    }

    // ---------------- 四称：摄魂鬼 ----------------
    const int pSoul4 = Progress(rid, kQ4Soul);
    if (pSoul4 == 0 && npcName == "幸存者" && flag == "1")
    {
        int t = Talk(rid, kQ4Soul);
        if (t < 2) { SetTalk(rid, kQ4Soul, t + 1); return true; }
        SetProgress(rid, kQ4Soul, 1);
        SetTalk(rid, kQ4Soul, 0);
        return true;
    }
    if (pSoul4 == 1 && npcName == "摄魂鬼" && flag == "1")
    {
        return true;
    }
    if (pSoul4 == 2 && npcName == "幸存者" && flag == "1")
    {
        FinishQuest4(role, rid, kQ4Soul, U("四称_摄魂鬼"), 0, 150, "龙之鳞",
                     nullptr, chat, popup);
        return true;
    }

    // ---------------- 四称：滋扰高小姐的妖怪 ----------------
    const int pPig = Progress(rid, kQ4Pig);
    if (pPig == 0 && npcName == "高老先生" && flag == "1")
    {
        int t = Talk(rid, kQ4Pig);
        if (t < 2) { SetTalk(rid, kQ4Pig, t + 1); return true; }
        SetProgress(rid, kQ4Pig, 1);
        SetTalk(rid, kQ4Pig, 0);
        return true;
    }
    if (pPig == 1 && npcName == "高小姐" && flag == "1")
    {
        SetProgress(rid, kQ4Pig, 2);
        return true;
    }
    if (pPig == 2 && npcName == "猪八戒" && flag == "1")
    {
        return true;
    }
    if (pPig == 3 && npcName == "高老先生" && flag == "1")
    {
        FinishQuest4(role, rid, kQ4Pig, U("四称_八戒"), 5000, 150, "清风白雪",
                     nullptr, chat, popup);
        return true;
    }
    // ---------------- 五称：天宫名菜 ----------------
    const int pDish = Progress(rid, kQ5Dish);
    if (pDish == 0 && npcName == "雷鸟" && flag == "1")
    {
        SetProgress(rid, kQ5Dish, 1);
        SetTalk(rid, kQ5Dish, 0);
        return true;
    }
    if (pDish == 1 && npcName == "仙女" && flag == "1")
    {
        int t = Talk(rid, kQ5Dish);
        if (t < 3) { SetTalk(rid, kQ5Dish, t + 1); return true; }
        return true;
    }
    if (pDish == 2 && npcName == "雷鸟" && flag == "1")
    {
        if (TakeItem(rid, "天宫的名菜", 1))
            FinishQuest5(role, rid, kQ5Dish, U("五称_名菜"), 8000, 400,
                         "百炼精铁", "无所不能", chat, popup);
        else if (chat) *chat += "#R你身上没有天宫的名菜。";
        return true;
    }

    // ---------------- 五称：天宫玉酒 ----------------
    const int pWine = Progress(rid, kQ5Wine);
    if (pWine == 0 && npcName == "牛妖" && flag == "1")
    {
        SetProgress(rid, kQ5Wine, 1);
        SetTalk(rid, kQ5Wine, 0);
        return true;
    }
    if (pWine == 1 && npcName == "王母娘娘" && flag == "1")
    {
        int t = Talk(rid, kQ5Wine);
        if (t < 2) { SetTalk(rid, kQ5Wine, t + 1); return true; }
        return true;
    }
    if (pWine == 2 && npcName == "牛魔王" && flag == "1")
    {
        if (TakeItem(rid, "天宫玉酒", 1))
            FinishQuest5(role, rid, kQ5Wine, U("五称_玉酒"), 8000, 400,
                         nullptr, nullptr, chat, popup);
        else if (chat) *chat += "#R你身上没有天宫玉酒。";
        return true;
    }

    // ---------------- 五称：找到紫霞 ----------------
    const int pZixia = Progress(rid, kQ5Zixia);
    if (pZixia == 0 && npcName == "紫霞" && flag == "1")
    {
        SetProgress(rid, kQ5Zixia, 1);
        SetTalk(rid, kQ5Zixia, 0);
        return true;
    }
    if (pZixia == 1 && npcName == "绝地魔" && flag == "1")
    {
        return true;
    }
    if (pZixia == 2 && npcName == "紫霞" && flag == "1")
    {
        if (TakeItem(rid, "紫青宝剑", 1))
            FinishQuest5(role, rid, kQ5Zixia, U("五称_紫霞"), 16000, 800,
                         nullptr, nullptr, chat, popup);
        else if (chat) *chat += "#R你身上没有紫青宝剑。";
        return true;
    }
    // ---------------- 六称：孽缘 ----------------
    const int pFate = Progress(rid, kQ6Fate);
    if (pFate == 0 && npcName == "菩提祖师" && flag == "1")
    {
        int t = Talk(rid, kQ6Fate);
        if (t < 4) { SetTalk(rid, kQ6Fate, t + 1); return true; }
        SetProgress(rid, kQ6Fate, 1);
        SetTalk(rid, kQ6Fate, 0);
        return true;
    }
    if (pFate == 1 && (npcName == "道士" || npcName == "游方术士" || npcName == "陈百万") && flag == "1")
    {
        const char* key = npcName == "道士" ? "六称_徒弟道"
                        : npcName == "游方术士" ? "六称_徒弟术" : "六称_徒弟百";
        SetGuideFlag(rid, key);
        const int all = GuideFlag(rid, U("六称_徒弟道")) + GuideFlag(rid, U("六称_徒弟术")) +
                        GuideFlag(rid, U("六称_徒弟百"));
        if (all >= 3)
        {
            SetProgress(rid, kQ6Fate, 2);
            SetTalk(rid, kQ6Fate, 0);
        }
        return true;
    }
    if (pFate == 2 && npcName == "菩提祖师" && flag == "1")
    {
        int t = Talk(rid, kQ6Fate);
        if (t < 5) { SetTalk(rid, kQ6Fate, t + 1); return true; }
        return true;
    }

    // ---------------- 六称：孽缘之太上老君 ----------------
    const int pLaozun = Progress(rid, kQ6Laozun);
    if (pLaozun == 0 && npcName == "道士" && flag == "1")
    {
        SetProgress(rid, kQ6Laozun, 1);
        return true;
    }
    if (pLaozun == 1 && npcName == "太上老君" && flag == "1")
    {
        SetProgress(rid, kQ6Laozun, 2);
        return true;
    }
    if (pLaozun == 2 && npcName == "道士" && flag == "1")
    {
        FinishQuest6(role, rid, kQ6Laozun, U("六称_老君"), 0, 0, 0, nullptr, nullptr, chat, popup);
        return true;
    }

    // ---------------- 六称：孽缘之思情 ----------------
    const int pLove = Progress(rid, kQ6Love);
    if (pLove == 0 && npcName == "陈百万" && flag == "1")
    {
        SetProgress(rid, kQ6Love, 1);
        return true;
    }
    if (pLove == 1 && npcName == "陈夫人" && flag == "1")
    {
        SetProgress(rid, kQ6Love, 2);
        return true;
    }
    if (pLove == 2 && npcName == "陈百万" && flag == "1")
    {
        FinishQuest6(role, rid, kQ6Love, U("六称_思情"), 50000, 0, 0, nullptr, nullptr, chat, popup);
        return true;
    }

    // ---------------- 六称：孽缘之海底妖尸 ----------------
    const int pCorpse = Progress(rid, kQ6Corpse);
    if (pCorpse == 0 && npcName == "游方术士" && flag == "1")
    {
        int t = Talk(rid, kQ6Corpse);
        if (t < 3) { SetTalk(rid, kQ6Corpse, t + 1); return true; }
        SetProgress(rid, kQ6Corpse, 1);
        SetTalk(rid, kQ6Corpse, 0);
        return true;
    }
    if (pCorpse == 1 && npcName == "千年妖尸" && flag == "1")
    {
        return true;
    }
    if (pCorpse == 2 && npcName == "游方术士" && flag == "1")
    {
        if (TakeItem(rid, "剃刀", 1))
            FinishQuest6(role, rid, kQ6Corpse, U("六称_妖尸"), 0, 1600, 0, nullptr, nullptr, chat, popup);
        else if (chat) *chat += "#R你身上没有剃刀。";
        return true;
    }

    // ---------------- 七称：玄天神鞭 ----------------
    const int pWhip = Progress(rid, kQ7Whip);
    if (pWhip == 0 && npcName == "沙铁匠" && flag == "1")
    {
        int t = Talk(rid, kQ7Whip);
        if (t < 2) { SetTalk(rid, kQ7Whip, t + 1); return true; }
        SetProgress(rid, kQ7Whip, 1);
        SetTalk(rid, kQ7Whip, 0);
        return true;
    }
    if (pWhip == 1 && npcName == "李靖" && flag == "1")
    {
        SetProgress(rid, kQ7Whip, 2);
        return true;
    }
    if (pWhip == 2 && npcName == "多头神魔" && flag == "1")
    {
        return true;
    }
    if (pWhip == 3 && npcName == "李靖" && flag == "1")
    {
        SetProgress(rid, kQ7Whip, 4);
        ItemStore::AddNamed(rid, "玄天神鞭", 1);
        std::string err;
        RoleSaveData(role, &err);
        return true;
    }
    if (pWhip == 4 && npcName == "沙铁匠" && flag == "1")
    {
        if (GetNum(rid, kQ7Whip, "交鞭") == 1)
        {
            FinishQuest7(role, rid, kQ7Whip, U("七称_神鞭"), 0, 1000, 0, nullptr, chat, popup);
            return true;
        }
        if (HasItem(rid, "玄天神鞭", 1) && TakeItem(rid, "玄天神鞭", 1))
        {
            SetNum(rid, kQ7Whip, "交鞭", 1);
            if (chat) *chat += "#G这是真的玄天神鞭!我终于见到了!";
        }
        else if (chat) *chat += "#R请先把玄天神鞭交给沙铁匠。";
        return true;
    }

    // ---------------- 七称：拯救唐僧 ----------------
    const int pTang = Progress(rid, kQ7Tang);
    if (pTang == 0 && npcName == "玄空" && flag == "1")
    {
        int t = Talk(rid, kQ7Tang);
        if (t < 1) { SetTalk(rid, kQ7Tang, t + 1); return true; }
        SetProgress(rid, kQ7Tang, 1);
        SetTalk(rid, kQ7Tang, 0);
        return true;
    }
    if (pTang == 1 && npcName == "观音姐姐" && flag == "1" && !GinActive(rid))
    {
        int t = Talk(rid, kQ7Tang);
        if (t < 5) { SetTalk(rid, kQ7Tang, t + 1); return true; }
        SetProgress(rid, kQ7Tang, 2);
        SetTalk(rid, kQ7Tang, 0);
        return true;
    }
    if (pTang == 2 && npcName == "天一神将" && flag == "1")
    {
        if (HasItem(rid, "龙鳞", 1) && HasItem(rid, "绿烟如梦", 1) &&
            TakeItem(rid, "龙鳞", 1) && TakeItem(rid, "绿烟如梦", 1))
        {
            SetProgress(rid, kQ7Tang, 3);
            ItemStore::AddNamed(rid, "仙露", 1);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G观音大士托嘱我告诉你快带着仙露去救治玄奘。";
        }
        else if (chat) *chat += "#R还需要龙鳞和绿烟如梦。";
        return true;
    }
    if (pTang == 3 && (npcName == "玄裝" || npcName == "玄奘") && flag == "1")
    {
        if (TakeItem(rid, "仙露", 1))
        {
            SetProgress(rid, kQ7Tang, 4);
            if (chat) *chat += "#G多谢，我感觉好多了……该回去找观音姐姐了。";
        }
        else if (chat) *chat += "#R你身上没有仙露。";
        return true;
    }
    if (pTang == 4 && npcName == "观音姐姐" && flag == "1" && !GinActive(rid))
    {
        int t = Talk(rid, kQ7Tang);
        if (t < 1) { SetTalk(rid, kQ7Tang, t + 1); return true; }
        FinishQuest7(role, rid, kQ7Tang, U("七称_唐僧"), 0, 5500, 0, nullptr, chat, popup);
        return true;
    }

    // ---------------- 八称：妙法莲华经 ----------------
    const int pSutra8 = Progress(rid, kQ8Sutra);
    if (pSutra8 == 0 && npcName == "紫霞" && flag == "1")
    {
        int t = Talk(rid, kQ8Sutra);
        if (t < 3) { SetTalk(rid, kQ8Sutra, t + 1); return true; }
        SetProgress(rid, kQ8Sutra, 1);
        SetTalk(rid, kQ8Sutra, 0);
        return true;
    }
    if (pSutra8 == 1 && npcName == "法明方丈" && flag == "1")
    {
        SetProgress(rid, kQ8Sutra, 2);
        return true;
    }
    if (pSutra8 == 2 && npcName == "断情蛛" && flag == "1")
    {
        return true;
    }
    if (pSutra8 == 3 && npcName == "紫霞" && flag == "1")
    {
        if (GetNum(rid, kQ8Sutra, "交经") == 1)
        {
            FinishQuest8(role, rid, kQ8Sutra, U("八称_妙法"), 0, 7000, 0, nullptr, chat, popup);
            return true;
        }
        if (HasItem(rid, "妙法莲华经", 1) && TakeItem(rid, "妙法莲华经", 1))
        {
            SetNum(rid, kQ8Sutra, "交经", 1);
            if (chat) *chat += "#G谢谢你为我取来经书。我终于可以解脱。";
        }
        else if (chat) *chat += "#R请先把妙法莲华经交给紫霞。";
        return true;
    }

    // ---------------- 八称：一万三千年之前 ----------------
    const int pPast8 = Progress(rid, kQ8Past);
    if (pPast8 == 0 && npcName == "孙悟空" && flag == "1")
    {
        int t = Talk(rid, kQ8Past);
        if (t < 6) { SetTalk(rid, kQ8Past, t + 1); return true; }
        SetProgress(rid, kQ8Past, 1);
        SetTalk(rid, kQ8Past, 0);
        return true;
    }
    if (pPast8 == 1 && (npcName == "天之战神" || npcName == "地之战神" || npcName == "人之战神") && flag == "1")
    {
        return true;
    }
    if (pPast8 == 1 && npcName == "小白" && flag == "1")
    {
        const bool all = GetNum(rid, kQ8Past, "天") == 1 && GetNum(rid, kQ8Past, "地") == 1 &&
                         GetNum(rid, kQ8Past, "人") == 1;
        if (!all)
        {
            if (chat) *chat += "#R还需击败天、地、人三位战神。";
            return true;
        }
        int t = Talk(rid, kQ8Past);
        if (t < 3) { SetTalk(rid, kQ8Past, t + 1); return true; }
        SetProgress(rid, kQ8Past, 2);
        ItemStore::AddNamed(rid, "金箍棒", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#G得到金箍棒，把它交给孙悟空。";
        return true;
    }
    if (pPast8 == 2 && npcName == "孙悟空" && flag == "1")
    {
        if (TakeItem(rid, "金箍棒", 1))
        {
            FinishQuest8(role, rid, kQ8Past, U("八称_金箍"), 0, 7000, 0, nullptr, chat, popup);
        }
        else if (chat) *chat += "#R请先把金箍棒交给孙悟空。";
        return true;
    }

    // ---------------- 九称：斧头帮的白虎 ----------------
    const int pTiger9 = Progress(rid, kQ9Tiger);
    if (pTiger9 == 0 && npcName == "至尊小宝" && flag == "1")
    {
        int t = Talk(rid, kQ9Tiger);
        if (t < 3) { SetTalk(rid, kQ9Tiger, t + 1); return true; }
        SetProgress(rid, kQ9Tiger, 1);
        SetTalk(rid, kQ9Tiger, 0);
        return true;
    }
    if (pTiger9 == 1 && npcName == "白虎" && flag == "1")
    {
        return true;
    }
    if (pTiger9 == 2 && npcName == "至尊小宝" && flag == "1")
    {
        SetProgress(rid, kQ9Tiger, 3);
        return true;
    }
    if (pTiger9 == 3 && npcName == "晶晶姑娘" && flag == "1")
    {
        if (GetNum(rid, kQ9Tiger, "交镜") == 0)
        {
            if (TakeItem(rid, "照妖镜", 1))
            {
                SetNum(rid, kQ9Tiger, "交镜", 1);
                if (chat) *chat += "#G咦，怎么在你手里?";
            }
            else if (chat) *chat += "#R请先把照妖镜交给晶晶姑娘。";
            return true;
        }
        int t = Talk(rid, kQ9Tiger);
        if (t < 4) { SetTalk(rid, kQ9Tiger, t + 1); return true; }
        SetProgress(rid, kQ9Tiger, 4);
        SetTalk(rid, kQ9Tiger, 0);
        ItemStore::AddNamed(rid, "金箍", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#G得到金箍，回去和至尊小宝聊聊。";
        return true;
    }
    if (pTiger9 == 4 && npcName == "至尊小宝" && flag == "1")
    {
        FinishQuest9(role, rid, kQ9Tiger, U("九称_白虎"), 0, 5000, 0, nullptr, chat, popup);
        return true;
    }

    // ---------------- 九称：抹杀孙悟空 ----------------
    const int pWukong9 = Progress(rid, kQ9Wukong);
    if (pWukong9 == 0 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ9Wukong);
        if (t < 1) { SetTalk(rid, kQ9Wukong, t + 1); return true; }
        SetProgress(rid, kQ9Wukong, 1);
        SetTalk(rid, kQ9Wukong, 0);
        return true;
    }
    if (pWukong9 == 1 && npcName == "孙悟空" && flag == "1")
    {
        return true;
    }
    if (pWukong9 == 2 && npcName == "孙悟空" && flag == "1")
    {
        int t = Talk(rid, kQ9Wukong);
        if (t < 2) { SetTalk(rid, kQ9Wukong, t + 1); return true; }
        SetTalk(rid, kQ9Wukong, 0);
        return true;
    }
    if (pWukong9 == 2 && npcName == "菩提祖师" && flag == "1")
    {
        SetProgress(rid, kQ9Wukong, 3);
        return true;
    }
    if (pWukong9 == 3 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ9Wukong);
        if (t < 2) { SetTalk(rid, kQ9Wukong, t + 1); return true; }
        return true;
    }
    if (pWukong9 == 4 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ9Wukong);
        if (t < 2) { SetTalk(rid, kQ9Wukong, t + 1); return true; }
        FinishQuest9(role, rid, kQ9Wukong, U("九称_悟空"), 0, 20000, 0, nullptr, chat, popup);
        return true;
    }

    // ---------------- 九称：蟠桃园的山妖 ----------------
    const int pMount9 = Progress(rid, kQ9Mountain);
    if (pMount9 == 0 && npcName == "采星仙女" && flag == "1")
    {
        SetProgress(rid, kQ9Mountain, 1);
        return true;
    }
    if (pMount9 == 1 && (npcName == "野山妖" || npcName == "山鬼") && flag == "1")
    {
        return true;
    }
    if (pMount9 == 2 && npcName == "采星仙女" && flag == "1")
    {
        int t = Talk(rid, kQ9Mountain);
        if (t < 1) { SetTalk(rid, kQ9Mountain, t + 1); return true; }
        FinishQuest9(role, rid, kQ9Mountain, U("九称_山妖"), 100000, 7000, 0, nullptr, chat, popup);
        return true;
    }

    // ---------------- 十称：九生九死 ----------------
    const int pNine = Progress(rid, kQ10Nine);
    if (pNine == 0 && npcName == "孙悟空" && flag == "1")
    {
        if (TakeItem(rid, "金箍", 1))
        {
            SetProgress(rid, kQ10Nine, 1);
            SetNum(rid, kQ10Nine, "菩提", 1);
            SetTalk(rid, kQ10Nine, 0);
        }
        else if (chat) *chat += "#R请先把金箍交给孙悟空。";
        return true;
    }
    if (pNine == 1 && npcName == "孙悟空" && flag == "1")
    {
        int t = Talk(rid, kQ10Nine);
        if (t < 3) { SetTalk(rid, kQ10Nine, t + 1); return true; }
        SetTalk(rid, kQ10Nine, 0);
        return true;
    }
    if (pNine == 1 && npcName == "鸿蒙老祖" && flag == "1")
    {
        return true;
    }
    if (pNine == 2 && npcName == "孙悟空" && flag == "1")
    {
        int t = Talk(rid, kQ10Nine);
        if (t < 5) { SetTalk(rid, kQ10Nine, t + 1); return true; }
        FinishQuest10(role, rid, 0, 60000, 0, chat, popup);
        return true;
    }

    // ---------------- 十一称：佛家宝物 ----------------
    const int pTre = Progress(rid, kQ11Treasure);
    if (pTre == 0 && npcName == "李世民" && flag == "1")
    {
        SetProgress(rid, kQ11Treasure, 1);
        SetTalk(rid, kQ11Treasure, 0);
        RoleAddExp(role, 43230);
        std::string err; RoleSaveData(role, &err);
        return true;
    }
    if (pTre == 1 && npcName == "玄奘" && flag == "1")
    {
        int t = Talk(rid, kQ11Treasure);
        if (t < 8) { SetTalk(rid, kQ11Treasure, t + 1); return true; }
        SetProgress(rid, kQ11Treasure, 2);
        SetTalk(rid, kQ11Treasure, 0);
        return true;
    }
    if (pTre == 2 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ11Treasure);
        if (t < 5) { SetTalk(rid, kQ11Treasure, t + 1); return true; }
        SetProgress(rid, kQ11Treasure, 3);
        SetTalk(rid, kQ11Treasure, 0);
        static const char* kNine[9] = { "王母娘娘", "哪吒", "二郎神", "李靖", "千里眼",
                                        "南天王", "仙女", "太上老君", "嫦娥" };
        for (int i = 0; i < 9; ++i) SetNum(rid, kQ11Treasure, kNine[i], 0);
        return true;
    }
    if (pTre == 3 && flag == "1" &&
        (npcName == "王母娘娘" || npcName == "哪吒" || npcName == "二郎神" ||
         npcName == "李靖" || npcName == "千里眼" || npcName == "南天王" ||
         npcName == "仙女" || npcName == "太上老君" || npcName == "嫦娥"))
    {
        SetNum(rid, kQ11Treasure, npcName.c_str(), 1);
        static const char* kNine[9] = { "王母娘娘", "哪吒", "二郎神", "李靖", "千里眼",
                                        "南天王", "仙女", "太上老君", "嫦娥" };
        int done = 0;
        for (int i = 0; i < 9; ++i) if (GetNum(rid, kQ11Treasure, kNine[i]) == 1) ++done;
        if (done >= 9)
        {
            SetProgress(rid, kQ11Treasure, 4);
        }
        return true;
    }
    if (pTre == 4 && npcName == "玉皇大帝" && flag == "1")
    {
        int t = Talk(rid, kQ11Treasure);
        if (t < 2) { SetTalk(rid, kQ11Treasure, t + 1); return true; }
        SetProgress(rid, kQ11Treasure, 5);
        SetTalk(rid, kQ11Treasure, 0);
        return true;
    }
    if (pTre == 5 && npcName == "观音姐姐" && flag == "1" && !GinActive(rid))
    {
        int t = Talk(rid, kQ11Treasure);
        if (t < 4) { SetTalk(rid, kQ11Treasure, t + 1); return true; }
        SetProgress(rid, kQ11Treasure, 6);
        SetTalk(rid, kQ11Treasure, 0);
        return true;
    }
    if (pTre == 6 && npcName == "玉狐仙" && flag == "1")
    {
        return true;
    }
    if (pTre == 7 && npcName == "观音姐姐" && flag == "1" && !GinActive(rid))
    {
        int t = Talk(rid, kQ11Treasure);
        if (t < 1) { SetTalk(rid, kQ11Treasure, t + 1); return true; }
        SetProgress(rid, kQ11Treasure, 8);
        SetTalk(rid, kQ11Treasure, 0);
        return true;
    }
    if (pTre == 8 && npcName == "玄奘" && flag == "1")
    {
        if (TakeItem(rid, "锦斓袈裟", 1) && TakeItem(rid, "九环锡杖", 1))
        {
            FinishQuest11(role, rid, kQ11Treasure, U("十一称_宝物"), 0, 50, 0, 0, nullptr, 0, chat, popup);
        }
        else if (chat) *chat += "#R需要同时带着锦斓袈裟和九环锡杖。";
        return true;
    }

    // ---------------- 十一称：紫霞的金铃 ----------------
    const int pBell = Progress(rid, kQ11Bell);
    if (pBell == 0 && npcName == "紫霞" && flag == "1")
    {
        int t = Talk(rid, kQ11Bell);
        if (t < 16) { SetTalk(rid, kQ11Bell, t + 1); return true; }
        SetProgress(rid, kQ11Bell, 1);
        SetTalk(rid, kQ11Bell, 0);
        SetNum(rid, kQ11Bell, "给铃", 0);
        ItemStore::AddNamed(rid, "紫霞仙子的金铃", 1);
        return true;
    }
    if (pBell == 1 && npcName == "孙悟空" && flag == "1")
    {
        if (GetNum(rid, kQ11Bell, "给铃") == 0)
        {
            if (TakeItem(rid, "紫霞仙子的金铃", 1))
            {
                SetNum(rid, kQ11Bell, "给铃", 1);
                SetTalk(rid, kQ11Bell, 0);
            }
            else if (chat) *chat += "#R请先把紫霞仙子的金铃带来。";
            return true;
        }
        int t = Talk(rid, kQ11Bell);
        if (t < 10) { SetTalk(rid, kQ11Bell, t + 1); return true; }
        return true;
    }
    if (pBell == 2 && npcName == "紫霞" && flag == "1")
    {
        int t = Talk(rid, kQ11Bell);
        if (t < 3) { SetTalk(rid, kQ11Bell, t + 1); return true; }
        FinishQuest11(role, rid, kQ11Bell, U("十一称_紫霞"), 0, 50, 0, 0, "孔雀明王羽", 5, chat, popup);
        return true;
    }

    // ---------------- 十一称：夕阳武士 ----------------
    const int pSam = Progress(rid, kQ11Samurai);
    if (pSam == 0 && npcName == "夕阳武士" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 12) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 1);
        SetTalk(rid, kQ11Samurai, 0);
        return true;
    }
    if (pSam == 1 && npcName == "菩提祖师" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 14) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 2);
        SetTalk(rid, kQ11Samurai, 0);
        return true;
    }
    if (pSam == 2 && npcName == "平等王" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 7) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 3);
        SetTalk(rid, kQ11Samurai, 0);
        return true;
    }
    if (pSam == 3 && npcName == "平等王" && (flag == "1" || flag == "2"))
    {
        if (!SpendMasterExp(role, 100000))
        {
            if (chat) *chat += "#R你身上没有足够的师贡，拿什么跟我赌。";
            return true;
        }
        if ((rand() % 16) < 6)
        {
            SetProgress(rid, kQ11Samurai, 4);
            SetTalk(rid, kQ11Samurai, 0);
            if (chat) *chat += "#Y哎呀，居然被你蒙中了。";
        }
        else if (chat) *chat += "#Y哈哈，你输了，再来再来。";
        return true;
    }
    if (pSam == 3 && npcName == "平等王" && flag == "99") return true;
    if (pSam == 4 && npcName == "平等王" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 12) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 5);
        SetTalk(rid, kQ11Samurai, 0);
        return true;
    }
    if (pSam == 5 && npcName == "马面" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 4) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 6);
        SetTalk(rid, kQ11Samurai, 0);
        return true;
    }
    if (pSam == 6 && npcName == "天一神将" && flag == "1")
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 4) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        return true;
    }
    if (pSam == 7 && npcName == "马面" && flag == "1" && GetNum(rid, kQ11Samurai, "交灯") == 0)
    {
        if (TakeItem(rid, "引魂灯", 1))
        {
            SetNum(rid, kQ11Samurai, "交灯", 1);
            SetTalk(rid, kQ11Samurai, 0);
        }
        else if (chat) *chat += "#R请先把引魂灯带来。";
        return true;
    }
    if (pSam == 7 && npcName == "马面" && flag == "1" && GetNum(rid, kQ11Samurai, "交灯") == 1)
    {
        int t = Talk(rid, kQ11Samurai);
        if (t < 5) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 8);
        SetTalk(rid, kQ11Samurai, 0);
        ItemStore::AddNamed(rid, "移魂换魄简", 1);
        return true;
    }
    if (pSam == 8 && npcName == "东海龙王" && flag == "1")
    {
        if (!HasItem(rid, "移魂换魄简", 1))
        {
            if (chat) *chat += "#R需要先用移魂换魄简变成龟丞相。";
            return true;
        }
        int t = Talk(rid, kQ11Samurai);
        if (t < 5) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        SetProgress(rid, kQ11Samurai, 9);
        SetTalk(rid, kQ11Samurai, 0);
        TakeItem(rid, "移魂换魄简", 1);    // lua: 变成龟丞相后这张简就用掉了
        ItemStore::AddNamed(rid, "附魂珠", 1);
        return true;
    }
    if (pSam == 9 && npcName == "夕阳武士" && flag == "1")
    {
        if (GetNum(rid, kQ11Samurai, "附魂") == 0)
        {
            if (TakeItem(rid, "附魂珠", 1))
            {
                SetNum(rid, kQ11Samurai, "附魂", 1);
                SetTalk(rid, kQ11Samurai, 0);
            }
            else if (chat) *chat += "#R请先把附魂珠带来。";
            return true;
        }
        int t = Talk(rid, kQ11Samurai);
        if (t < 12) { SetTalk(rid, kQ11Samurai, t + 1); return true; }
        FinishQuest11(role, rid, kQ11Samurai, U("十一称_武士"), 0, 100, 0, 0, nullptr, 0, chat, popup);
        return true;
    }

    // ---------------- 十二称：度亡经 ----------------
    const int pDu = Progress(rid, kQ12DuWang);
    if (pDu == 0 && npcName == "刘伯钦" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 5) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        SetProgress(rid, kQ12DuWang, 1);
        SetTalk(rid, kQ12DuWang, 0);
        return true;
    }
    if (pDu == 1 && npcName == "黑无常" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 3) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        SetProgress(rid, kQ12DuWang, 2);
        SetTalk(rid, kQ12DuWang, 0);
        return true;
    }
    if (pDu == 2 && npcName == "秦广王" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 2) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        SetProgress(rid, kQ12DuWang, 3);
        SetTalk(rid, kQ12DuWang, 0);
        return true;
    }
    if (pDu == 3 && npcName == "黑无常" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 5) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        SetProgress(rid, kQ12DuWang, 4);
        SetTalk(rid, kQ12DuWang, 0);
        return true;
    }
    if (pDu == 4 && npcName == "空慈方丈" && flag == "1")
    {
        int t = Talk(rid, kQ12DuWang);
        if (t < 5) { SetTalk(rid, kQ12DuWang, t + 1); return true; }
        return true;
    }
    if (pDu == 5 && npcName == "刘伯钦" && flag == "1")
    {
        if (TakeItem(rid, "度亡经", 1))
            FinishQuest12(role, rid, kQ12DuWang, U("十二称_度亡"), 0, 50, 0, 0, nullptr, 0, chat, popup);
        else if (chat) *chat += "#R请先把度亡经带来。";
        return true;
    }

    // ---------------- 十二称：玄奘身世 ----------------
    const int pXz = Progress(rid, kQ12Xuanzang);
    if (pXz == 0 && npcName == "殷温娇" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 6) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        SetProgress(rid, kQ12Xuanzang, 1);
        SetTalk(rid, kQ12Xuanzang, 0);
        return true;
    }
    if (pXz == 1 && npcName == "法明方丈" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 7) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        SetProgress(rid, kQ12Xuanzang, 2);
        SetTalk(rid, kQ12Xuanzang, 0);
        ItemStore::AddNamed(rid, "血书", 1);
        return true;
    }
    if (pXz == 2 && npcName == "玄奘" && flag == "1")
    {
        if (!HasItem(rid, "血书", 1))
        {
            if (chat) *chat += "#R请先去金山寺拿回血书。";
            return true;
        }
        SetProgress(rid, kQ12Xuanzang, 3);
        SetTalk(rid, kQ12Xuanzang, 0);
        TakeItem(rid, "血书", 1);          // lua: items[1]:接受(1)
        return true;
    }
    if (pXz == 3 && npcName == "玄奘" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 2) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        return true;
    }
    if (pXz == 3 && npcName == "东海龙王" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 6) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        SetProgress(rid, kQ12Xuanzang, 4);
        SetTalk(rid, kQ12Xuanzang, 0);
        return true;
    }
    if (pXz == 4 && npcName == "殷温娇" && flag == "1")
    {
        if (!HasItem(rid, "血书", 1))
        {
            if (chat) *chat += "#R请带着血书回来。";
            return true;
        }
        TakeItem(rid, "血书", 1);
        SetProgress(rid, kQ12Xuanzang, 5);
        SetTalk(rid, kQ12Xuanzang, 0);
        return true;
    }
    if (pXz == 5 && npcName == "殷温娇" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 2) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        return true;
    }
    if (pXz == 5 && npcName == "刘洪" && flag == "1")
    {
        int t = Talk(rid, kQ12Xuanzang);
        if (t < 2) { SetTalk(rid, kQ12Xuanzang, t + 1); return true; }
        return true;
    }

    // ---------------- 十二称：四圣戏禅心 ----------------
    const int pFour = Progress(rid, kQ12Four);
    if (pFour == 0 && npcName == "老妇人" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 1);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 1 && npcName == "三小姐" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 3) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 2);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 2 && npcName == "山贼" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 3) { SetTalk(rid, kQ12Four, t + 1); return true; }
        return true;
    }
    if (pFour == 3 && npcName == "黄哥" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 4);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 4 && npcName == "沙铁匠" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 3) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 5);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 5 && npcName == "老猴精" && flag == "1")
    {
        return true;
    }
    if (pFour == 6 && npcName == "山贼" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 3) { SetTalk(rid, kQ12Four, t + 1); return true; }
        return true;
    }
    if (pFour == 7 && npcName == "三小姐" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 8);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 8 && npcName == "二小姐" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 1) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 9);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 9 && npcName == "满堂春" && flag == "1")
    {
        SetProgress(rid, kQ12Four, 10);
        return true;
    }
    if (pFour == 10 && npcName == "满堂春" && flag == "1")
    {
        if (SpendMasterExp(role, 10000))
        {
            SetProgress(rid, kQ12Four, 11);
            ItemStore::AddNamed(rid, "手镯", 1);
        }
        else if (chat) *chat += "#R你身上没有足够的师贡。";
        return true;
    }
    if (pFour == 11 && npcName == "二小姐" && flag == "1")
    {
        if (TakeItem(rid, "手镯", 1))
        {
            SetProgress(rid, kQ12Four, 12);
            SetTalk(rid, kQ12Four, 0);
        }
        else if (chat) *chat += "#R请先取回手镯。";
        return true;
    }
    if (pFour == 12 && npcName == "大小姐" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 4) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 13);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 13 && npcName == "守禅僧" && flag == "1")
    {
        SetProgress(rid, kQ12Four, 14);
        return true;
    }
    if (pFour == 14 && npcName == "雷鸟怪" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 15);
        SetTalk(rid, kQ12Four, 0);
        return true;
    }
    if (pFour == 15 && npcName == "雷鸟" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 16);
        SetTalk(rid, kQ12Four, 0);
        ItemStore::AddNamed(rid, "雷鸟的书信", 1);
        return true;
    }
    if (pFour == 16 && npcName == "雷鸟怪" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 2) { SetTalk(rid, kQ12Four, t + 1); return true; }
        SetProgress(rid, kQ12Four, 17);
        SetTalk(rid, kQ12Four, 0);
        ItemStore::AddNamed(rid, "佛谕", 1);
        return true;
    }
    if (pFour == 17 && npcName == "守禅僧" && flag == "1")
    {
        return true;
    }
    if (pFour == 17 && npcName == "琼芝草苗" && flag == "1")
    {
        SetProgress(rid, kQ12Four, 18);
        ItemStore::AddNamed(rid, "九叶琼芝草", 1);
        return true;
    }
    if (pFour == 18 && npcName == "大小姐" && flag == "1")
    {
        if (TakeItem(rid, "九叶琼芝草", 1))
        {
            SetProgress(rid, kQ12Four, 19);
            SetTalk(rid, kQ12Four, 0);
        }
        else if (chat) *chat += "#R请先把九叶琼芝草带来。";
        return true;
    }
    if (pFour == 19 && npcName == "老夫人" && flag == "1")
    {
        int t = Talk(rid, kQ12Four);
        if (t < 4) { SetTalk(rid, kQ12Four, t + 1); return true; }
        FinishQuest12(role, rid, kQ12Four, U("十二称_老妇"), 0, 200, 0, 0, nullptr, 0, chat, popup);
        return true;
    }

    // ---------------- 十三称：取经路上 ----------------
    const int pRoad = Progress(rid, kQ13Road);
    if (pRoad == 0 && npcName == "仙女姐姐" && flag == "1")
    {
        SetProgress(rid, kQ13Road, 1);
        SetTalk(rid, kQ13Road, 0);
        return true;
    }
    if (pRoad == 1 && npcName == "猪八戒" && flag == "1")
    {
        int t = Talk(rid, kQ13Road);
        if (t < 10) { SetTalk(rid, kQ13Road, t + 1); return true; }
        SetProgress(rid, kQ13Road, 2);
        SetTalk(rid, kQ13Road, 0);
        return true;
    }
    if (pRoad == 2 && npcName == "胜天籁" && flag == "1")
    {
        int t = Talk(rid, kQ13Road);
        if (t < 3) { SetTalk(rid, kQ13Road, t + 1); return true; }
        SetProgress(rid, kQ13Road, 3);
        SetTalk(rid, kQ13Road, 0);
        return true;
    }
    if (pRoad == 3 && npcName == "多头神魔" && flag == "1")
    {
        int t = Talk(rid, kQ13Road);
        if (t < 3) { SetTalk(rid, kQ13Road, t + 1); return true; }
        return true;
    }
    if (pRoad == 4 && npcName == "猪八戒" && flag == "1")
    {
        if (TakeItem(rid, "九齿钉耙", 1))
        {
            SetProgress(rid, kQ13Road, 5);
            SetTalk(rid, kQ13Road, 0);
            AddRep(rid, 100);
            if (chat) *chat += "#Y你成功点化猪八戒，得到100点声望，去找沙和尚。";
        }
        else if (chat) *chat += "#R请把九齿钉耙带回来。";
        return true;
    }
    if (pRoad == 5 && npcName == "沙和尚" && flag == "1")
    {
        int t = Talk(rid, kQ13Road);
        if (t < 2) { SetTalk(rid, kQ13Road, t + 1); return true; }
        SetProgress(rid, kQ13Road, 6);
        SetTalk(rid, kQ13Road, 0);
        return true;
    }
    if (pRoad == 6 && npcName == "王母娘娘" && flag == "1")
    {
        int t = Talk(rid, kQ13Road);
        if (t < 4) { SetTalk(rid, kQ13Road, t + 1); return true; }
        SetProgress(rid, kQ13Road, 7);
        SetTalk(rid, kQ13Road, 0);
        ItemStore::AddNamed(rid, "诏书", 1);
        return true;
    }
    if (pRoad == 7 && npcName == "沙和尚" && flag == "1")
    {
        if (GetNum(rid, kQ13Road, "给诏") == 0)
        {
            if (TakeItem(rid, "诏书", 1))
            {
                SetNum(rid, kQ13Road, "给诏", 1);
                SetTalk(rid, kQ13Road, 0);
            }
            else if (chat) *chat += "#R请先去天宫拿诏书。";
            return true;
        }
        int t = Talk(rid, kQ13Road);
        if (t < 5) { SetTalk(rid, kQ13Road, t + 1); return true; }
        return true;
    }

    // ---------------- 十三称：偷吃人参果 ----------------
    const int pGin = Progress(rid, kQ13Ginseng);
    if (pGin == 0 && npcName == "明月" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 6) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 1);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 1 && npcName == "袁天罡" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 5) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 2);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 2 && npcName == "袁天罡" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 2) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 3);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 3 && (npcName == "清风" || npcName == "明月") && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 6) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 4);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 4 && npcName == "南天王" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 3) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 5);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 5 && npcName == "王五" && flag == "1")
    {
        SetProgress(rid, kQ13Ginseng, 6);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 6 && npcName == "南天王" && flag == "1")
    {
        SetProgress(rid, kQ13Ginseng, 7);
        SetTalk(rid, kQ13Ginseng, 0);
        ItemStore::AddNamed(rid, "瞌睡虫", 2);
        return true;
    }
    if (pGin == 7 && (npcName == "清风" || npcName == "明月") && flag == "1")
    {
        const char* key = (npcName == "清风") ? "睡清风" : "睡明月";
        if (GetNum(rid, kQ13Ginseng, key) == 0)
        {
            if (TakeItem(rid, "瞌睡虫", 1))
            {
                SetNum(rid, kQ13Ginseng, key, 1);
                if (npcName == "清风") ItemStore::AddNamed(rid, "金击子", 1);
                else ItemStore::AddNamed(rid, "丹盘", 2);
            }
            else if (chat) *chat += "#R需要瞌睡虫。";
            return true;
        }
        if (GetNum(rid, kQ13Ginseng, "睡清风") == 1 && GetNum(rid, kQ13Ginseng, "睡明月") == 1)
        {
            SetProgress(rid, kQ13Ginseng, 8);
            SetTalk(rid, kQ13Ginseng, 0);
        }
        return true;
    }
    if (pGin == 8 && npcName == "人参果树" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 2) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 9);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 9 && npcName == "人参果园土地" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 5) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 10);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 10 && npcName == "人参果树" && flag == "1")
    {
        SetProgress(rid, kQ13Ginseng, 11);
        SetTalk(rid, kQ13Ginseng, 0);
        ItemStore::AddNamed(rid, "人参果", 1);
        return true;
    }
    if (pGin == 11 && (npcName == "清风" || npcName == "明月") && flag == "1")
    {
        const char* key = (npcName == "清风") ? "归清风" : "归明月";
        const char* item = (npcName == "清风") ? "金击子" : "丹盘";
        if (GetNum(rid, kQ13Ginseng, key) == 0)
        {
            if (TakeItem(rid, item, 1))
            {
                SetNum(rid, kQ13Ginseng, key, 1);
            }
            else if (chat) *chat += "#R请带着道具回来。";
            return true;
        }
        if (GetNum(rid, kQ13Ginseng, "归清风") == 1 && GetNum(rid, kQ13Ginseng, "归明月") == 1)
        {
            SetProgress(rid, kQ13Ginseng, 12);
            SetTalk(rid, kQ13Ginseng, 0);
        }
        return true;
    }
    if (pGin == 12 && npcName == "人参果树" && flag == "1")
    {
        if (GetNum(rid, kQ13Ginseng, "树战") == 0)
        {
        }
        else if (GetNum(rid, kQ13Ginseng, "树战") == 1)
        {
            SetNum(rid, kQ13Ginseng, "树战", 2);
        }
        return true;
    }
    if (pGin == 13 && npcName == "袁天罡" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 4) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 14);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 14 && npcName == "灵兽仙" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 5) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 15);
        SetTalk(rid, kQ13Ginseng, 0);
        return true;
    }
    if (pGin == 15 && npcName == "观音姐姐" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 3) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        SetProgress(rid, kQ13Ginseng, 16);
        SetTalk(rid, kQ13Ginseng, 0);
        ItemStore::AddNamed(rid, "净瓶", 1);
        return true;
    }
    if (pGin == 16 && npcName == "人参果树" && flag == "1")
    {
        if (TakeItem(rid, "净瓶", 1))
        {
            SetProgress(rid, kQ13Ginseng, 17);
            SetTalk(rid, kQ13Ginseng, 0);
        }
        else if (chat) *chat += "#R请先拿到净瓶。";
        return true;
    }
    if (pGin == 17 && npcName == "镇元大仙" && flag == "1")
    {
        int t = Talk(rid, kQ13Ginseng);
        if (t < 3) { SetTalk(rid, kQ13Ginseng, t + 1); return true; }
        FinishQuest13(role, rid, kQ13Ginseng, U("十三称_偷吃"), 200, 0, 0, nullptr, 0, chat, popup);
        return true;
    }

    return false;
}

// ALT+G 给 NPC 物品（lua task:任务NPC给予，等价服务端「角色_给予」+ 界面_给予.lua）
//   本工程原有的对话分支全部写成「背包里有 X 才出『交出 X』菜单」，菜单 1 号项就是给物推进。
//   所以这里复用同一套分支：先走一次对话拿菜单，再自动替玩家点 1 号项，最后用「物品在库里少没少」
//   判定剧情到底收没收 —— 只有真收了才返回 true，别的物品照旧走普通给予流程。
bool OnNpcGive(RoleInfo& role, const std::string& npcName, const std::string& itemName,
               int qty, long long silver, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    if (rid <= 0 || npcName.empty()) return false;
    (void)qty;   // 剧情都按「一件」收（lua items[1]:接受(1) / cash 定额）

    // 十四称「三打白骨精」：lua 任务NPC给予（466-499）是 ALT+G 逐件收，靠 寻物 记「哪一味已经给了」，
    //   两味齐才 进度=14；猪八戒(18)/嫦娥(19) 同样直接收道具推进。
    //   这三处必须放在通用 Deliver 之前，否则会被「代打菜单」误吃掉、又不推进。
    if (!itemName.empty() && QuestStore::HasQuest(rid, kQ14Bone))
    {
        const int p14 = Progress(rid, kQ14Bone);
        if (npcName == "太上老君" && p14 == 13 &&
            (itemName == "青月灵草" || itemName == "火凤之睛"))
        {
            const char* key = (itemName == "青月灵草") ? "寻物_青月灵草" : "寻物_火凤之睛";
            const char* other = (itemName == "青月灵草") ? "火凤之睛" : "青月灵草";
            if (GetNum(rid, kQ14Bone, key) > 0)
            {
                // lua：self.寻物[名称] 已经是 1 就不再接受（也不扣第二件）
                if (chat) *chat += "#G这一味老君已经收下了，还差#R" + std::string(other) + "#W。";
                return true;
            }
            if (!TakeItem(rid, itemName, 1)) return true;   // 调用方已先查背包有货
            SetNum(rid, kQ14Bone, key, 1);
            if (GetNum(rid, kQ14Bone, "寻物_青月灵草") > 0 &&
                GetNum(rid, kQ14Bone, "寻物_火凤之睛") > 0)
            {
                SetProgress(rid, kQ14Bone, 14);
                SetTalk(rid, kQ14Bone, 0);
                ItemStore::AddNamed(rid, "乾坤八卦镜", 1);
            }
            return true;
        }
        if (npcName == "猪八戒" && p14 == 18 && itemName == "嫦娥的饰物")
        {
            if (!TakeItem(rid, itemName, 1)) return true;
            SetProgress(rid, kQ14Bone, 19);
            SetTalk(rid, kQ14Bone, 0);
            ItemStore::AddNamed(rid, "八戒的情书", 1);
            return true;
        }
        if (npcName == "嫦娥" && p14 == 19 && itemName == "八戒的情书")
        {
            if (!TakeItem(rid, itemName, 1)) return true;
            SetProgress(rid, kQ14Bone, 20);
            SetTalk(rid, kQ14Bone, 0);
            return true;
        }
    }

    auto CountName = [&](const std::string& nm) -> int
    {
        std::vector<DbItem> bag;
        if (!ItemStore::LoadBag(rid, bag)) return 0;
        int n = 0;
        for (auto& it : bag) if (it.name == nm) n += it.count;
        return n;
    };
    // 走一次「对话 + 菜单 1 号项」——和玩家点 NPC 再选「交出 XX」是同一条路径
    auto Deliver = [&](std::string* cOut, std::string* pOut) -> bool
    {
        std::string body, c, p;
        TransferReq x;
        if (!OnNpcDialog(role, npcName, &body, &c, &p, &x)) return false;   // 这只 NPC 不归剧情管
        if (body.find("\nmenu\n") != std::string::npos)
        {
            std::string c2, p2;
            TransferReq x2;
            if (OnNpcMenu(role, npcName, "1", &c2, &p2, &x2))
            {
                if (!c2.empty()) c = c2;
                if (!p2.empty()) p = p2;
            }
        }
        if (cOut) *cOut = c;
        if (pOut) *pOut = p;
        return true;
    };

    std::string c, p;
    if (!itemName.empty())
    {
        const int before = CountName(itemName);
        if (before <= 0) return false;          // 背包里本来没有这件，谈不上给
        if (!Deliver(&c, &p)) return false;
        if (CountName(itemName) >= before) return false;   // 剧情没吃 → 交给普通给予流程
    }
    else if (silver > 0)                        // lua 任务NPC给予 的 cash 参数（如天寿老人 2000 两）
    {
        const long long before = M5SilverOf(rid);
        if (before <= 0) return false;
        if (!Deliver(&c, &p)) return false;
        if (M5SilverOf(rid) >= before) return false;       // 没扣到银子
    }
    else return false;

    if (chat && !c.empty()) *chat += c;
    if (popup && !p.empty()) *popup += p;
    return true;
}

bool BattleTarget(RoleInfo& role, const std::string& npcName, std::string* script)
{
    const long long rid = Rid(role);
    // 坐骑一优先
    if (npcName == "白衣文士" && Progress(rid, kQ15Mount1) == 1)
    {
        *script = "scripts/war/坐骑剧情/坐骑1_白衣文士.lua";
        return true;
    }
    if (npcName == "冰熊守卫" && Progress(rid, kQ15Mount1) == 5)
    {
        *script = "scripts/war/坐骑剧情/坐骑1_冰熊守卫.lua";
        return true;
    }
    if (npcName == "鱼怪" && Progress(rid, kQ15Mount1) == 14)
    {
        *script = "scripts/war/坐骑剧情/坐骑1_鱼怪.lua";
        return true;
    }
    if (npcName == "贾有钱" && Progress(rid, kQ15Mount1) == 17)
    {
        *script = "scripts/war/坐骑剧情/坐骑1_贾有钱.lua";
        return true;
    }
    // 坐骑二
    if (npcName == "灵兽大仙" && Progress(rid, kQ15Mount2) == 1)
    {
        *script = "scripts/war/坐骑剧情/坐骑2_灵兽大仙.lua";
        return true;
    }
    if (npcName == "蛤蟆精" && Progress(rid, kQ15Mount2) == 4)
    {
        *script = "scripts/war/坐骑剧情/坐骑2_蛤蟆精.lua";
        return true;
    }
    // 坐骑三
    if (npcName == "千年巨鳄" && Progress(rid, kQ15Mount3) == 3)
    {
        *script = "scripts/war/坐骑剧情/坐骑3_千年巨鳄.lua";
        return true;
    }
    if (npcName == "无名小妖" && Progress(rid, kQ15Mount3) == 5)
    {
        *script = "scripts/war/坐骑剧情/坐骑3_无名小妖.lua";
        return true;
    }
    // 坐骑四
    //   注意：点 NPC 时先查 BattleTarget、后开对话，故这些入口都带 Talk 门槛，
    //   保证「先看完该说的台词（菜单点到最后一句）再点 NPC 才进战斗」
    if (npcName == "无名小妖" && Progress(rid, kQ15Mount4) == 1 &&
        Talk(rid, kQ15Mount4) >= 7)
    {
        *script = "scripts/war/坐骑剧情/坐骑4_无名小妖.lua";
        return true;
    }
    if (npcName == "狐狸贝贝" && Progress(rid, kQ15Mount4) == 7)
    {
        *script = "scripts/war/坐骑剧情/坐骑4_狐狸贝贝.lua";
        return true;
    }
    if (npcName == "玄奘" && Progress(rid, kQ15Mount4) == 10 &&
        Talk(rid, kQ15Mount4) >= 36)
    {
        *script = "scripts/war/坐骑剧情/坐骑4_心魔.lua";
        return true;
    }
    if (IsMount4LuoYang(npcName) && Progress(rid, kQ15Mount4) == 4 &&
        Talk(rid, kQ15Mount4) >= 15)
    {
        *script = "scripts/war/坐骑剧情/坐骑4_黑风老妖.lua";
        return true;
    }
    if (IsMount4LuoYang(npcName) && Progress(rid, kQ15Mount4) == 8 &&
        Talk(rid, kQ15Mount4) >= 27)
    {
        *script = "scripts/war/坐骑剧情/坐骑4_黑风老妖.lua";
        return true;
    }
    if (IsMount4LuoYang(npcName) && Progress(rid, kQ15Mount4) == 11 &&
        Talk(rid, kQ15Mount4) >= 38)
    {
        // lua 是 进入战斗(脚本,NPC,3)：n=3 时额外召唤 金木水火土之魔 5 只
        //   本引擎战斗模板按脚本名索引，故用副本名 _3 映射到 6 敌阵容
        *script = "scripts/war/坐骑剧情/坐骑4_黑风老妖_3.lua";
        return true;
    }
    // 坐骑五：幽冥地鬼（金铭神珠·打劫）与绝地魔（混沌神珠）
    //   两个都是「先说完台词再开战」，带 Talk 门槛
    // 坐骑五：幽冥地鬼（金铭神珠·打劫，lua 是菜单选 1 才进战）与绝地魔（混沌神珠，说完自动进战）
    if (npcName == "幽冥地鬼" && Progress(rid, M5QGold) == 1 &&
        GetNum(rid, M5QGold, "打劫") == 1)
    {
        *script = "scripts/war/坐骑剧情/坐骑5_幽冥地鬼.lua";
        return true;
    }
    if (npcName == "绝地魔" && Progress(rid, M5QChaos) == 1 &&
        Talk(rid, M5QChaos) >= 5)
    {
        *script = "scripts/war/坐骑剧情/坐骑5_绝地魔.lua";
        return true;
    }
    // 坐骑六：罗小蚨三战（梦魇1/2/3），都在「说完最后一句台词后」点 NPC 进战
    if (npcName == "罗小蚨" && Progress(rid, kQ15Mount6) == 1 &&
        Talk(rid, kQ15Mount6) >= 14)
    {
        *script = "scripts/war/坐骑剧情/坐骑6_梦魇1.lua";
        // lua：进战即 self.进度 = 2（死了也无妨），故此处直接推进，避免战败卡死
        SetProgress(rid, kQ15Mount6, 2);
        SetTalk(rid, kQ15Mount6, 15);
        return true;
    }
    if (npcName == "罗小蚨" && Progress(rid, kQ15Mount6) == 3 &&
        Talk(rid, kQ15Mount6) >= 32)
    {
        *script = "scripts/war/坐骑剧情/坐骑6_梦魇2.lua";
        return true;
    }
    if (npcName == "罗小蚨" && Progress(rid, kQ15Mount6) == 6 &&
        Talk(rid, kQ15Mount6) >= 60)
    {
        *script = "scripts/war/坐骑剧情/坐骑6_梦魇3.lua";
        return true;
    }
    // 十四称优先（疯牛怪/女子/老妇人/老头/白骨精 与旧称同名，避免被旧称分支抢占）
    if (npcName == "疯牛怪" && Progress(rid, kQ14Bone) == 7)
    {
        *script = "scripts/task/称谓剧情/称谓14_三打白骨精.lua";
        return true;
    }
    if (npcName == "女子" && Progress(rid, kQ14Bone) == 8)
    {
        *script = "scripts/task/称谓剧情/称谓14_三打白骨精_2.lua";
        return true;
    }
    if (npcName == "老妇人" && Progress(rid, kQ14Bone) == 14)
    {
        *script = "scripts/task/称谓剧情/称谓14_三打白骨精_3.lua";
        return true;
    }
    if (npcName == "老头" && Progress(rid, kQ14Bone) == 20)
    {
        *script = "scripts/task/称谓剧情/称谓14_三打白骨精_4.lua";
        return true;
    }
    if (npcName == "白骨精" && Progress(rid, kQ14Bone) == 23)
    {
        *script = "scripts/task/称谓剧情/称谓14_三打白骨精_5.lua";
        return true;
    }
    // 十三称优先（沙和尚/猪八戒等与旧称同名，避免被旧称分支抢占）
    if (npcName == "多头神魔" && Progress(rid, kQ13Road) == 3)
    {
        *script = "scripts/task/称谓剧情/称谓13_取经路上.lua";
        return true;
    }
    if (npcName == "沙和尚" && Progress(rid, kQ13Road) == 7 &&
        GetNum(rid, kQ13Road, "给诏") == 1)
    {
        *script = "scripts/task/称谓剧情/称谓13_取经路上_2.lua";
        return true;
    }
    if (npcName == "抢药的飞贼" && Progress(rid, kQFly) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓1_教训飞贼.lua";
        return true;
    }
    if (npcName == "食婴鬼" && Progress(rid, kQGhost) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓1_教训食婴鬼.lua";
        return true;
    }
    if (npcName == "食婴鬼的手下" && Progress(rid, kQHand) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓1_教训食婴鬼手下.lua";
        return true;
    }
    if (npcName == "初江王" && Progress(rid, kQ2Soul) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓2_定魂珠.lua";
        return true;
    }
    if (npcName == "抢经的黑熊" && Progress(rid, kQ2Sutra) == 3)
    {
        *script = "scripts/task/称谓剧情/称谓2_般若多罗密心经.lua";
        return true;
    }
    if (npcName == "春三十娘" && Progress(rid, kQ3Spring) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓3_春三十娘.lua";
        return true;
    }
    if (npcName == "山贼之灵" && Progress(rid, kQ3Bandit) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓3_山贼之灵.lua";
        return true;
    }
    if (npcName == "伶俐鬼" && Progress(rid, kQ3Pearl) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓3_夜光珠.lua";
        return true;
    }
    if (npcName == "哪吒" && Progress(rid, kQ4Army) == 2 && GetNum(rid, kQ4Army, "哪吒") == 0)
    {
        SetNum(rid, kQ4Army, "当前", 1);
        *script = "scripts/task/称谓剧情/称谓4_加入天兵_哪吒.lua";
        return true;
    }
    if (npcName == "二郎神" && Progress(rid, kQ4Army) == 2 && GetNum(rid, kQ4Army, "杨戬") == 0)
    {
        SetNum(rid, kQ4Army, "当前", 2);
        *script = "scripts/task/称谓剧情/称谓4_加入天兵_杨戬.lua";
        return true;
    }
    if (npcName == "牛魔王" && Progress(rid, kQ4Army) == 4)
    {
        SetNum(rid, kQ4Army, "当前", 3);
        *script = "scripts/task/称谓剧情/称谓4_加入天兵_牛魔王.lua";
        return true;
    }
    if (npcName == "沙和尚" && Progress(rid, kQ4Shard) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓4_四琉璃碎片.lua";
        return true;
    }
    if (npcName == "摄魂鬼" && Progress(rid, kQ4Soul) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓4_摄魂鬼.lua";
        return true;
    }
    if (npcName == "猪八戒" && Progress(rid, kQ4Pig) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓4_滋扰高小姐的妖怪.lua";
        return true;
    }
    if (npcName == "仙女" && Progress(rid, kQ5Dish) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓5_天宫名菜.lua";
        return true;
    }
    if (npcName == "王母娘娘" && Progress(rid, kQ5Wine) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓5_天宫玉酒.lua";
        return true;
    }
    if (npcName == "绝地魔" && Progress(rid, kQ5Zixia) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓5_找到紫霞.lua";
        return true;
    }
    if (npcName == "菩提祖师" && Progress(rid, kQ6Fate) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓6_孽缘.lua";
        return true;
    }
    if (npcName == "千年妖尸" && Progress(rid, kQ6Corpse) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓6_孽缘之海底妖尸.lua";
        return true;
    }
    if (npcName == "多头神魔" && Progress(rid, kQ7Whip) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓7_玄天神鞭.lua";
        return true;
    }
    if (npcName == "翻天鬼" && Progress(rid, kQ7Tang) == 2 && GetNum(rid, kQ7Tang, "翻") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓7_拯救唐僧_翻.lua";
        return true;
    }
    if (npcName == "冰风怪" && Progress(rid, kQ7Tang) == 2 && GetNum(rid, kQ7Tang, "冰") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓7_拯救唐僧_冰.lua";
        return true;
    }
    if (npcName == "断情蛛" && Progress(rid, kQ8Sutra) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓8_妙法莲华经.lua";
        return true;
    }
    if (npcName == "天之战神" && Progress(rid, kQ8Past) == 1 && GetNum(rid, kQ8Past, "天") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓8_一万三千年之前_天.lua";
        return true;
    }
    if (npcName == "地之战神" && Progress(rid, kQ8Past) == 1 && GetNum(rid, kQ8Past, "地") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓8_一万三千年之前_地.lua";
        return true;
    }
    if (npcName == "人之战神" && Progress(rid, kQ8Past) == 1 && GetNum(rid, kQ8Past, "人") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓8_一万三千年之前_人.lua";
        return true;
    }
    if (npcName == "白虎" && Progress(rid, kQ9Tiger) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓9_斧头帮的白虎.lua";
        return true;
    }
    if (npcName == "孙悟空" && Progress(rid, kQ9Wukong) == 1)
    {
        *script = "scripts/task/称谓剧情/称谓9_抹杀孙悟空.lua";
        return true;
    }
    if (npcName == "玉皇大帝" && Progress(rid, kQ9Wukong) == 3)
    {
        const int step = GetNum(rid, kQ9Wukong, "玉帝");
        if (step == 0) *script = "scripts/task/称谓剧情/称谓9_抹杀孙悟空_1.lua";
        else if (step == 1) *script = "scripts/task/称谓剧情/称谓9_抹杀孙悟空_2.lua";
        else *script = "scripts/task/称谓剧情/称谓9_抹杀孙悟空_3.lua";
        return true;
    }
    if (npcName == "野山妖" && Progress(rid, kQ9Mountain) == 1 && GetNum(rid, kQ9Mountain, "山妖") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓9_蟠桃园的山妖_妖.lua";
        return true;
    }
    if (npcName == "山鬼" && Progress(rid, kQ9Mountain) == 1 && GetNum(rid, kQ9Mountain, "山鬼") == 0)
    {
        *script = "scripts/task/称谓剧情/称谓9_蟠桃园的山妖_鬼.lua";
        return true;
    }
    if (npcName == "鸿蒙老祖" && Progress(rid, kQ10Nine) == 1)
    {
        int step = GetNum(rid, kQ10Nine, "菩提");
        if (step < 1) step = 1;
        if (step > 9) step = 9;
        *script = "scripts/task/称谓剧情/称谓10_九生九死_" + std::to_string(step) + ".lua";
        return true;
    }
    if (npcName == "玉狐仙" && Progress(rid, kQ11Treasure) == 6)
    {
        *script = "scripts/task/称谓剧情/称谓11_佛家宝物.lua";
        return true;
    }
    if (npcName == "孙悟空" && Progress(rid, kQ11Bell) == 1 &&
        GetNum(rid, kQ11Bell, "给铃") == 1)
    {
        *script = "scripts/task/称谓剧情/称谓11_紫霞的金铃.lua";
        return true;
    }
    if (npcName == "天一神将" && Progress(rid, kQ11Samurai) == 6)
    {
        *script = "scripts/task/称谓剧情/称谓11_夕阳武士.lua";
        return true;
    }
    if (npcName == "空慈方丈" && Progress(rid, kQ12DuWang) == 4)
    {
        *script = "scripts/task/称谓剧情/称谓12_度亡经.lua";
        return true;
    }
    if (npcName == "刘洪" && Progress(rid, kQ12Xuanzang) == 5)
    {
        *script = "scripts/task/称谓剧情/称谓12_玄奘身世.lua";
        return true;
    }
    if (npcName == "老猴精" && Progress(rid, kQ12Four) == 5)
    {
        *script = "scripts/task/称谓剧情/称谓12_四圣戏禅心_2.lua";
        return true;
    }
    if (npcName == "山贼" && Progress(rid, kQ12Four) == 2)
    {
        *script = "scripts/task/称谓剧情/称谓12_四圣戏禅心_1.lua";
        return true;
    }
    if (npcName == "山贼" && Progress(rid, kQ12Four) == 6)
    {
        *script = "scripts/task/称谓剧情/称谓12_四圣戏禅心_3.lua";
        return true;
    }
    if (npcName == "多头神魔" && Progress(rid, kQ13Road) == 3)
    {
        *script = "scripts/task/称谓剧情/称谓13_取经路上.lua";
        return true;
    }
    if (npcName == "沙和尚" && Progress(rid, kQ13Road) == 7 &&
        GetNum(rid, kQ13Road, "给诏") == 1)
    {
        *script = "scripts/task/称谓剧情/称谓13_取经路上_2.lua";
        return true;
    }
    if (npcName == "人参果树" && Progress(rid, kQ13Ginseng) == 12)
    {
        if (GetNum(rid, kQ13Ginseng, "树战") == 0)
        {
            *script = "scripts/task/称谓剧情/称谓13_偷吃人参果_1.lua";
            return true;
        }
        if (GetNum(rid, kQ13Ginseng, "树战") == 2)
        {
            *script = "scripts/task/称谓剧情/称谓13_偷吃人参果_2.lua";
            return true;
        }
    }
    return false;
}

bool OnBattleWin(RoleInfo& role, const std::string& scriptPath,
                 std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    if (scriptPath.find("称谓1_教训飞贼") != std::string::npos)
    {
        if (Progress(rid, kQFly) == 1) SetProgress(rid, kQFly, 2);
        if (chat) *chat += "#R你成功的击杀了飞贼，快回去找#G杜老板#W复命吧。";
        return true;
    }
    if (scriptPath.find("称谓1_教训食婴鬼.lua") != std::string::npos)
    {
        if (Progress(rid, kQGhost) == 2) SetProgress(rid, kQGhost, 3);
        if (chat) *chat += "#R你成功的击杀了食婴鬼，快回去找#G袁天罡#W复命吧。";
        return true;
    }
    if (scriptPath.find("称谓1_教训食婴鬼手下") != std::string::npos)
    {
        if (Progress(rid, kQHand) == 1) SetProgress(rid, kQHand, 2);
        if (chat) *chat += "#R你成功的击杀了食婴鬼的手下，回去告诉程夫人吧。";
        return true;
    }
    if (scriptPath.find("称谓2_定魂珠") != std::string::npos)
    {
        if (Progress(rid, kQ2Soul) == 1) SetProgress(rid, kQ2Soul, 2);
        TaskReward::AddSilver(rid, 1206);
        const long long before = role.DBNum("等级");
        RoleAddExp(role, 1920);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你得到1920点经验和1206两银子和定魂珠。";
        (void)before;
        return true;
    }
    if (scriptPath.find("称谓2_般若多罗密心经") != std::string::npos)
    {
        if (Progress(rid, kQ2Sutra) == 3) SetProgress(rid, kQ2Sutra, 4);
        ItemStore::AddNamed(rid, "般若多罗密心经", 1);
        TaskReward::AddSilver(rid, 1536);
        RoleAddExp(role, 330000);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你得到330000点经验和1536两银子和般若多罗密心经。";
        return true;
    }
    if (scriptPath.find("称谓3_春三十娘") != std::string::npos)
    {
        if (Progress(rid, kQ3Spring) == 1) SetProgress(rid, kQ3Spring, 2);
        TaskReward::AddSilver(rid, 23987);
        RoleAddExp(role, 445458);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#R你获得445458经验和23987两银子！";
        return true;
    }
    if (scriptPath.find("称谓3_山贼之灵") != std::string::npos)
    {
        if (Progress(rid, kQ3Bandit) == 1) SetProgress(rid, kQ3Bandit, 2);
        TaskReward::AddSilver(rid, 4268);
        RoleAddExp(role, 15847);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#R你打败了山贼之灵，获得了15847经验和4268两银子！";
        return true;
    }
    if (scriptPath.find("称谓3_夜光珠") != std::string::npos)
    {
        if (Progress(rid, kQ3Pearl) == 1) SetProgress(rid, kQ3Pearl, 2);
        TaskReward::AddSilver(rid, 4587);
        RoleAddExp(role, 324541);
        ItemStore::AddNamed(rid, "夜光珠", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#R你打败了伶俐鬼，获得324541经验和4587银两和夜光珠！";
        return true;
    }
    if (scriptPath.find("称谓4_加入天兵") != std::string::npos)
    {
        const int cur = GetNum(rid, kQ4Army, "当前");
        SetNum(rid, kQ4Army, "当前", 0);
        if (cur == 1)
        {
            SetNum(rid, kQ4Army, "哪吒", 1);
            TaskReward::AddSilver(rid, 4568);
            RoleAddExp(role, 354842);
            if (chat) *chat += "#R你打败了三太子的亲兵，获得354842经验和4568银两！";
            if (GetNum(rid, kQ4Army, "杨戬") == 1 && Progress(rid, kQ4Army) == 2)
                SetProgress(rid, kQ4Army, 3);
        }
        else if (cur == 2)
        {
            SetNum(rid, kQ4Army, "杨戬", 1);
            TaskReward::AddSilver(rid, 6568);
            RoleAddExp(role, 374842);
            if (chat) *chat += "#R你打败了二郎神的亲兵，获得374842经验和6568银两！";
            if (GetNum(rid, kQ4Army, "哪吒") == 1 && Progress(rid, kQ4Army) == 2)
                SetProgress(rid, kQ4Army, 3);
        }
        else if (cur == 3)
        {
            if (Progress(rid, kQ4Army) == 4) SetProgress(rid, kQ4Army, 5);
            TaskReward::AddSilver(rid, 21945);
            RoleAddExp(role, 654584);
            if (chat) *chat += "#R你打败了牛魔王，获得654584经验和21945银两。";
        }
        std::string err;
        RoleSaveData(role, &err);
        return true;
    }
    if (scriptPath.find("称谓4_四琉璃碎片") != std::string::npos)
    {
        SetNum(rid, kQ4Shard, "沙僧", 1);
        ItemStore::AddNamed(rid, "琉璃盏碎片", 1);
        TaskReward::AddSilver(rid, 9844);
        RoleAddExp(role, 258417);
        if (GetNum(rid, kQ4Shard, "袁") == 1 && GetNum(rid, kQ4Shard, "转轮") == 1 &&
            GetNum(rid, kQ4Shard, "天寿") == 3)
            SetProgress(rid, kQ4Shard, 2);
        Log("[STORY4] 琉璃 袁=%d 转=%d 天=%d 进度=%d\n",
            GetNum(rid, kQ4Shard, "袁"), GetNum(rid, kQ4Shard, "转轮"),
            GetNum(rid, kQ4Shard, "天寿"), Progress(rid, kQ4Shard));
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#R你打败了沙和尚，获得了琉璃盏碎片！";
        return true;
    }
    if (scriptPath.find("称谓4_摄魂鬼") != std::string::npos)
    {
        if (Progress(rid, kQ4Soul) == 1) SetProgress(rid, kQ4Soul, 2);
        TaskReward::AddSilver(rid, 36542);
        RoleAddExp(role, 254214);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你打败了摄魂鬼，获得了254214经验和36542银两。";
        return true;
    }
    if (scriptPath.find("称谓4_滋扰高小姐的妖怪") != std::string::npos)
    {
        if (Progress(rid, kQ4Pig) == 2) SetProgress(rid, kQ4Pig, 3);
        TaskReward::AddSilver(rid, 65214);
        RoleAddExp(role, 454218);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#R你打败了猪八戒，获得了454218经验和65214两银子！！";
        return true;
    }
    if (scriptPath.find("称谓5_天宫名菜") != std::string::npos)
    {
        if (Progress(rid, kQ5Dish) == 1) SetProgress(rid, kQ5Dish, 2);
        ItemStore::AddNamed(rid, "天宫的名菜", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你得到了天宫的名菜。";
        return true;
    }
    if (scriptPath.find("称谓5_天宫玉酒") != std::string::npos)
    {
        if (Progress(rid, kQ5Wine) == 1) SetProgress(rid, kQ5Wine, 2);
        ItemStore::AddNamed(rid, "天宫玉酒", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你得到了天宫玉酒。";
        return true;
    }
    if (scriptPath.find("称谓5_找到紫霞") != std::string::npos)
    {
        if (Progress(rid, kQ5Zixia) == 1) SetProgress(rid, kQ5Zixia, 2);
        ItemStore::AddNamed(rid, "紫青宝剑", 1);
        std::string err;
        RoleSaveData(role, &err);
        if (chat) *chat += "#Y你抢回了紫青宝剑。";
        return true;
    }
    if (scriptPath.find("称谓6_孽缘.lua") != std::string::npos)
    {
        if (Progress(rid, kQ6Fate) == 2)
        {
            SetProgress(rid, kQ6Fate, 3);
            SetGuideFlag(rid, U("六称_孽缘"));
            AddRep(rid, 1600);
            RoleAddExp(role, 1320000);
            std::string err;
            RoleSaveData(role, &err);
            QuestStore::DeleteQuest(rid, kQ6Fate);
            if (popup) *popup += "#Y你揭开了孙悟空与白骨仙的孽缘，获得1600点声望、1320000点经验。";
            CheckSixthTitle(role, rid, chat, popup);
        }
        return true;
    }
    if (scriptPath.find("称谓6_孽缘之海底妖尸") != std::string::npos)
    {
        if (Progress(rid, kQ6Corpse) == 1)
        {
            SetProgress(rid, kQ6Corpse, 2);
            RoleAddExp(role, 820000);
            ItemStore::AddNamed(rid, "剃刀", 1);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你打败了海底妖尸，找回了剃刀。";
        }
        return true;
    }
    if (scriptPath.find("称谓7_玄天神鞭") != std::string::npos)
    {
        if (Progress(rid, kQ7Whip) == 2)
        {
            SetProgress(rid, kQ7Whip, 3);
            TaskReward::AddSilver(rid, 65425);
            RoleAddExp(role, 880000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#R你打败了多头神魔，获得880000经验和65425银两，回去找李靖复命。";
        }
        return true;
    }
    if (scriptPath.find("称谓7_拯救唐僧_翻") != std::string::npos)
    {
        if (Progress(rid, kQ7Tang) == 2)
        {
            SetNum(rid, kQ7Tang, "翻", 1);
            ItemStore::AddNamed(rid, "龙鳞", 1);
            TaskReward::AddSilver(rid, 4218);
            RoleAddExp(role, 678000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#R你获得678000经验和4218两银子，得到了龙鳞。";
        }
        return true;
    }
    if (scriptPath.find("称谓7_拯救唐僧_冰") != std::string::npos)
    {
        if (Progress(rid, kQ7Tang) == 2)
        {
            SetNum(rid, kQ7Tang, "冰", 1);
            ItemStore::AddNamed(rid, "绿烟如梦", 1);
            TaskReward::AddSilver(rid, 4218);
            RoleAddExp(role, 678000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#R你获得678000经验和4218两银子，得到了绿烟如梦。";
        }
        return true;
    }
    if (scriptPath.find("称谓8_妙法莲华经") != std::string::npos)
    {
        if (Progress(rid, kQ8Sutra) == 2)
        {
            SetProgress(rid, kQ8Sutra, 3);
            ItemStore::AddNamed(rid, "妙法莲华经", 1);
            TaskReward::AddSilver(rid, 51066);
            RoleAddExp(role, 938000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到938000点经验和51066两银子和妙法莲华经。";
        }
        return true;
    }
    if (scriptPath.find("称谓8_一万三千年之前") != std::string::npos)
    {
        if (Progress(rid, kQ8Past) == 1)
        {
            const char* key = 0;
            if (scriptPath.find("_天") != std::string::npos) key = "天";
            else if (scriptPath.find("_地") != std::string::npos) key = "地";
            else if (scriptPath.find("_人") != std::string::npos) key = "人";
            if (key && GetNum(rid, kQ8Past, key) == 0)
            {
                SetNum(rid, kQ8Past, key, 1);
                TaskReward::AddSilver(rid, 69451);
                RoleAddExp(role, 880000);
                std::string err;
                RoleSaveData(role, &err);
                if (chat) *chat += std::string("#Y你打败了") + key + "之战神，获得880000经验和69451银两。";
            }
        }
        return true;
    }

    if (scriptPath.find("称谓9_斧头帮的白虎") != std::string::npos)
    {
        if (Progress(rid, kQ9Tiger) == 1)
        {
            SetProgress(rid, kQ9Tiger, 2);
            RoleAddExp(role, 2000000);
            ItemStore::AddNamed(rid, "照妖镜", 1);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#R你打败了白虎，获得2000000经验，得到照妖镜。";
        }
        return true;
    }
    if (scriptPath.find("称谓9_抹杀孙悟空_") != std::string::npos)
    {
        if (Progress(rid, kQ9Wukong) == 3)
        {
            const int step = GetNum(rid, kQ9Wukong, "玉帝");
            SetNum(rid, kQ9Wukong, "玉帝", step + 1);
            if (step + 1 >= 3)
            {
                SetProgress(rid, kQ9Wukong, 4);
                RoleAddExp(role, 2000000);
                TaskReward::AddSilver(rid, 20000);
                std::string err;
                RoleSaveData(role, &err);
                if (chat) *chat += "#Y你得到2000000点经验和20000两银子。";
            }
            else if (chat)
            {
                *chat += std::string("#Y天界守卫已被击败 ") + std::to_string(step + 1) + "/3。";
            }
        }
        return true;
    }
    if (scriptPath.find("称谓9_抹杀孙悟空") != std::string::npos)
    {
        if (Progress(rid, kQ9Wukong) == 1)
        {
            SetProgress(rid, kQ9Wukong, 2);
            RoleAddExp(role, 3000000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#R你打败了孙悟空，获得3000000经验。";
        }
        return true;
    }
    if (scriptPath.find("称谓9_蟠桃园的山妖_") != std::string::npos)
    {
        if (Progress(rid, kQ9Mountain) == 1)
        {
            const bool isDemon = scriptPath.find("_妖") != std::string::npos;
            SetNum(rid, kQ9Mountain, isDemon ? "山妖" : "山鬼", 1);
            if (GetNum(rid, kQ9Mountain, "山妖") == 1 && GetNum(rid, kQ9Mountain, "山鬼") == 1)
                SetProgress(rid, kQ9Mountain, 2);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你清理了蟠桃园的妖物。";
        }
        return true;
    }
    if (scriptPath.find("称谓10_九生九死") != std::string::npos)
    {
        if (Progress(rid, kQ10Nine) == 1)
        {
            int step = GetNum(rid, kQ10Nine, "菩提");
            if (step < 1) step = 1;
            step += 1;
            SetNum(rid, kQ10Nine, "菩提", step);
            if (step >= 10 || step > 9)
            {
                SetProgress(rid, kQ10Nine, 2);
                RoleAddExp(role, 4000000);
                TaskReward::AddSilver(rid, 27000);
                std::string err;
                RoleSaveData(role, &err);
                if (chat) *chat += "#Y你通过九生九死的考验，得到4000000点经验和27000两银子，回去找孙悟空。";
            }
            else if (chat)
            {
                *chat += std::string("#Y九生九死 第") + std::to_string(step - 1) + "/9 场已通过。";
            }
        }
        return true;
    }
    if (scriptPath.find("称谓11_佛家宝物") != std::string::npos)
    {
        if (Progress(rid, kQ11Treasure) == 6)
        {
            SetProgress(rid, kQ11Treasure, 7);
            SetTalk(rid, kQ11Treasure, 0);
            ItemStore::AddNamed(rid, "锦斓袈裟", 1);
            ItemStore::AddNamed(rid, "九环锡杖", 1);
            RoleAddExp(role, 6300000);
            AddMasterExp(role, 50000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你降服玉狐仙，得到锦斓袈裟、九环锡杖、6300000点经验和50000师贡。";
        }
        return true;
    }
    if (scriptPath.find("称谓11_紫霞的金铃") != std::string::npos)
    {
        if (Progress(rid, kQ11Bell) == 1)
        {
            SetProgress(rid, kQ11Bell, 2);
            SetTalk(rid, kQ11Bell, 0);
            RoleAddExp(role, 5500000);
            AddMasterExp(role, 120000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你打赢了孙悟空，得到5500000点经验和120000师贡，回傲来国找紫霞。";
        }
        return true;
    }
    if (scriptPath.find("称谓11_夕阳武士") != std::string::npos)
    {
        if (Progress(rid, kQ11Samurai) == 6)
        {
            SetProgress(rid, kQ11Samurai, 7);
            SetTalk(rid, kQ11Samurai, 0);
            ItemStore::AddNamed(rid, "引魂灯", 1);
            RoleAddExp(role, 9130000);
            AddMasterExp(role, 287542);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你战胜了天一神将，得到9130000点经验、287542师贡和引魂灯。";
        }
        return true;
    }
    if (scriptPath.find("称谓12_度亡经") != std::string::npos)
    {
        if (Progress(rid, kQ12DuWang) == 4)
        {
            SetProgress(rid, kQ12DuWang, 5);
            SetTalk(rid, kQ12DuWang, 0);
            ItemStore::AddNamed(rid, "度亡经", 1);
            RoleAddExp(role, 7300000);
            AddMasterExp(role, 10000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你战胜大明天王，得到7300000点经验、10000师贡和度亡经。";
        }
        return true;
    }
    if (scriptPath.find("称谓12_玄奘身世") != std::string::npos)
    {
        if (Progress(rid, kQ12Xuanzang) == 5)
        {
            FinishQuest12(role, rid, kQ12Xuanzang, U("十二称_身世"), 0, 50, 207900, 120000,
                          nullptr, 0, chat, popup);
        }
        return true;
    }
    if (scriptPath.find("称谓12_四圣戏禅心_1") != std::string::npos)
    {
        if (Progress(rid, kQ12Four) == 2)
        {
            SetProgress(rid, kQ12Four, 3);
            SetTalk(rid, kQ12Four, 0);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y这山贼刀枪不入，你只觉妖气冲天——去打听他的来历吧。";
        }
        return true;
    }
    if (scriptPath.find("称谓12_四圣戏禅心_2") != std::string::npos)
    {
        if (Progress(rid, kQ12Four) == 5)
        {
            SetProgress(rid, kQ12Four, 6);
            SetTalk(rid, kQ12Four, 0);
            ItemStore::AddNamed(rid, "金铭石", 1);
            RoleAddExp(role, 6300000);
            AddMasterExp(role, 75000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你击败老猴精，夺回金铭石，得到6300000点经验和75000师贡。";
        }
        return true;
    }
    if (scriptPath.find("称谓12_四圣戏禅心_3") != std::string::npos)
    {
        if (Progress(rid, kQ12Four) == 6)
        {
            SetProgress(rid, kQ12Four, 7);
            SetTalk(rid, kQ12Four, 0);
            RoleAddExp(role, 5073250);
            AddMasterExp(role, 75000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你打败了千年树妖，得到5073250点经验和75000师贡。";
        }
        return true;
    }
    if (scriptPath.find("称谓13_取经路上_2") != std::string::npos)
    {
        if (Progress(rid, kQ13Road) == 7)
            FinishQuest13(role, rid, kQ13Road, U("十三称_路上"), 100, 5200000, 75000,
                          nullptr, 0, chat, popup);
        return true;
    }
    if (scriptPath.find("称谓13_取经路上") != std::string::npos)
    {
        if (Progress(rid, kQ13Road) == 3)
        {
            SetProgress(rid, kQ13Road, 4);
            SetTalk(rid, kQ13Road, 0);
            ItemStore::AddNamed(rid, "九齿钉耙", 1);
            RoleAddExp(role, 5200000);
            AddMasterExp(role, 75000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到5200000点经验、75000两师贡和九齿钉耙，交给猪八戒。";
        }
        return true;
    }
    if (scriptPath.find("称谓13_偷吃人参果_1") != std::string::npos)
    {
        if (Progress(rid, kQ13Ginseng) == 12)
        {
            SetNum(rid, kQ13Ginseng, "树战", 1);
            SetTalk(rid, kQ13Ginseng, 0);
            if (chat) *chat += "#Y你打倒了人参果树灵，但树根仍在——镇元大仙来了。";
        }
        return true;
    }
    if (scriptPath.find("称谓13_偷吃人参果_2") != std::string::npos)
    {
        if (Progress(rid, kQ13Ginseng) == 12)
        {
            SetProgress(rid, kQ13Ginseng, 13);
            SetTalk(rid, kQ13Ginseng, 0);
            SetNum(rid, kQ13Ginseng, "树战", 3);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你与镇元大仙斗成平手，他答应只要医活果树便结为八拜之交。";
        }
        return true;
    }
    if (scriptPath.find("坐骑1_贾有钱") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount1) == 17)
        {
            SetProgress(rid, kQ15Mount1, 18);
            SetTalk(rid, kQ15Mount1, 0);
            RoleAddExp(role, 1380000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到1380000点经验。";
        }
        return true;
    }
    if (scriptPath.find("坐骑1_鱼怪") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount1) == 14)
        {
            SetProgress(rid, kQ15Mount1, 15);
            SetTalk(rid, kQ15Mount1, 0);
            ItemStore::AddNamed(rid, "避水珠", 1);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G打退鱼怪，拿到了避水珠，交给赵大。";
        }
        return true;
    }
    if (scriptPath.find("坐骑1_冰熊守卫") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount1) == 5)
        {
            SetProgress(rid, kQ15Mount1, 6);
            SetTalk(rid, kQ15Mount1, 0);
            std::string err;
            RoleSaveData(role, &err);
        }
        return true;
    }
    if (scriptPath.find("坐骑1_白衣文士") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount1) == 1)
        {
            SetProgress(rid, kQ15Mount1, 2);
            SetTalk(rid, kQ15Mount1, 0);
            std::string err;
            RoleSaveData(role, &err);
        }
        return true;
    }
    if (scriptPath.find("坐骑2_灵兽大仙") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount2) == 1)
        {
            SetProgress(rid, kQ15Mount2, 2);
            SetTalk(rid, kQ15Mount2, 0);
            std::string err;
            RoleSaveData(role, &err);
        }
        return true;
    }
    if (scriptPath.find("坐骑2_蛤蟆精") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount2) == 4)
        {
            SetProgress(rid, kQ15Mount2, 5);
            SetTalk(rid, kQ15Mount2, 0);
            ItemStore::AddNamed(rid, "羊脂玉净瓶", 1);
            RoleAddExp(role, 171000);
            TaskReward::AddSilver(rid, 100000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到171000点经验，100000两银子。";
        }
        return true;
    }
    if (scriptPath.find("坐骑3_千年巨鳄") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount3) == 3)
        {
            SetProgress(rid, kQ15Mount3, 4);
            SetTalk(rid, kQ15Mount3, 0);
            RoleAddExp(role, 256000);
            TaskReward::AddSilver(rid, 50000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到256000点经验，50000两银子。";
        }
        return true;
    }
    if (scriptPath.find("坐骑3_无名小妖") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount3) == 5)
        {
            SetProgress(rid, kQ15Mount3, 6);
            SetTalk(rid, kQ15Mount3, 0);
            std::string err;
            RoleSaveData(role, &err);
        }
        return true;
    }
    // 坐骑四：无名小妖（抓回灵兽村）
    if (scriptPath.find("坐骑4_无名小妖") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount4) == 1)
        {
            SetProgress(rid, kQ15Mount4, 2);
            SetTalk(rid, kQ15Mount4, 7);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G你抓住了无名小妖，回去找白虎长老。";
        }
        return true;
    }
    // 坐骑四：狐狸贝贝（夺天罗）
    if (scriptPath.find("坐骑4_狐狸贝贝") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount4) == 7)
        {
            const std::string e = ItemStore::AddNamed(rid, "天罗", 1);
            if (!e.empty())
            {
                if (chat) *chat += "#Y你的背包已满，无法获得任务物品";
                return true;
            }
            SetProgress(rid, kQ15Mount4, 8);
            SetTalk(rid, kQ15Mount4, 26);
            RoleAddExp(role, 307200);
            TaskReward::AddSilver(rid, 120000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G" + std::string(kM4[25]);
            if (chat) *chat += "#Y你得到307200点经验，120000两银子。";
        }
        return true;
    }
    // 坐骑四：玄奘的心魔（得地网）
    if (scriptPath.find("坐骑4_心魔") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount4) == 10)
        {
            const std::string e = ItemStore::AddNamed(rid, "地网", 1);
            if (!e.empty())
            {
                if (chat) *chat += "#Y你的背包已满，无法获得任务物品";
                return true;
            }
            SetProgress(rid, kQ15Mount4, 11);
            SetTalk(rid, kQ15Mount4, 37);
            RoleAddExp(role, 460800);
            TaskReward::AddSilver(rid, 250000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G" + std::string(kM4[36]);
            if (chat) *chat += "#Y你得到460800点经验，250000两银子。";
        }
        return true;
    }
    // 坐骑四：黑风老妖（三次）
    if (scriptPath.find("坐骑4_黑风老妖") != std::string::npos)
    {
        const int p = Progress(rid, kQ15Mount4);
        if (p == 4)
        {
            SetProgress(rid, kQ15Mount4, 5);
            SetTalk(rid, kQ15Mount4, 16);
            RoleAddExp(role, 120000);
            TaskReward::AddSilver(rid, 60000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G" + std::string(kM4[15]);
            if (chat) *chat += "#Y你得到120000点经验，60000两银子。";
        }
        else if (p == 8)
        {
            SetProgress(rid, kQ15Mount4, 9);
            SetTalk(rid, kQ15Mount4, 28);
            RoleAddExp(role, 120000);
            TaskReward::AddSilver(rid, 60000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G" + std::string(kM4[27]);
            if (chat) *chat += "#Y你得到120000点经验，60000两银子。";
        }
        else if (p == 11)
        {
            SetProgress(rid, kQ15Mount4, 12);
            SetTalk(rid, kQ15Mount4, 38);
            RoleAddExp(role, 85000);
            TaskReward::AddSilver(rid, 42000);
            TakeItem(rid, "天罗", 1);
            TakeItem(rid, "地网", 1);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到85000点经验，42000两银子。";
        }
        return true;
    }
    // 坐骑五：幽冥地鬼（金铭神珠·打劫成功，lua 任务攻击事件 → 台词 11 + 完成）
    if (scriptPath.find("坐骑5_幽冥地鬼") != std::string::npos)
    {
        if (Progress(rid, M5QGold) == 1)
        {
            SetNum(rid, M5QGold, "打劫", 0);
            SetTalk(rid, M5QGold, 10);
            M5GivePearl(rid, M5QGold, "金铭神珠", chat);
            RoleAddExp(role, 240000);
            TaskReward::AddSilver(rid, 90000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#G" + std::string(kM5Gold[10]);
            if (chat) *chat += "#Y你得到240000点经验，90000两银子。";
        }
        return true;
    }
    // 坐骑五：绝地魔（混沌神珠）
    if (scriptPath.find("坐骑5_绝地魔") != std::string::npos)
    {
        if (Progress(rid, M5QChaos) == 1)
        {
            M5GivePearl(rid, M5QChaos, "混沌神珠", chat);
            RoleAddExp(role, 480000);
            TaskReward::AddSilver(rid, 150000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到480000点经验，150000两银子。";
        }
        return true;
    }
    // 坐骑五：赤焰妖（烈焰神珠，白骨山暗雷）
    if (scriptPath.find("坐骑5_赤焰妖") != std::string::npos)
    {
        if (Progress(rid, M5QFire) == 2)
        {
            M5GivePearl(rid, M5QFire, "烈焰神珠", chat);
            RoleAddExp(role, 300000);
            TaskReward::AddSilver(rid, 110000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y赤焰妖体内果然藏着烈焰神珠，你得到300000点经验，110000两银子。";
        }
        return true;
    }
    // 坐骑六：梦魇三战
    if (scriptPath.find("坐骑6_梦魇1") != std::string::npos)
    {
        // lua：不论胜负，只要进战 self.进度 = 2（BattleTarget 已推进）
        if (Progress(rid, kQ15Mount6) == 1)
        {
            SetProgress(rid, kQ15Mount6, 2);
            SetTalk(rid, kQ15Mount6, 15);
        }
        return true;
    }
    if (scriptPath.find("坐骑6_梦魇2") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount6) == 3)
        {
            SetProgress(rid, kQ15Mount6, 4);
            SetTalk(rid, kQ15Mount6, 33);
            const int sex = (int)role.DBNum("性别");
            if (chat) *chat += "#G" + M6Line(34, sex);
        }
        return true;
    }
    if (scriptPath.find("坐骑6_梦魇3") != std::string::npos)
    {
        if (Progress(rid, kQ15Mount6) == 6)
        {
            SetProgress(rid, kQ15Mount6, 7);
            SetTalk(rid, kQ15Mount6, 61);
            if (chat) *chat += "#G【坐骑剧情】梦魇已除，回四圣庄向麒麟村长复命。";
        }
        return true;
    }
    if (scriptPath.find("称谓14_三打白骨精_5") != std::string::npos)
    {
        if (Progress(rid, kQ14Bone) == 23)
        {
            FinishQuest14(role, rid, kQ14Bone, 2000, 980000, 60000, chat, popup);
            if (chat) *chat += "#Y你完成取经任务又一关，三打白骨精。";
        }
        return true;
    }
    if (scriptPath.find("称谓14_三打白骨精_4") != std::string::npos)
    {
        if (Progress(rid, kQ14Bone) == 20)
        {
            SetProgress(rid, kQ14Bone, 21);
            SetTalk(rid, kQ14Bone, 0);
            RoleAddExp(role, 51823);
            AddMasterExp(role, 10000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到51823点经验，10000两师贡。#G(啊! !要不是白骨仙分走了我-半法力， 哪会怕你这些小小修真仙，可恨的白骨仙，总有一天我要让你为此后悔。)我不是你的对手，可你也未必找得到我，哼! !";
        }
        return true;
    }
    if (scriptPath.find("称谓14_三打白骨精_3") != std::string::npos)
    {
        if (Progress(rid, kQ14Bone) == 14)
        {
            SetProgress(rid, kQ14Bone, 15);
            SetTalk(rid, kQ14Bone, 0);
            RoleAddExp(role, 4817400);
            AddMasterExp(role, 10000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到4817400点经验，10000两师贡。#G怎...怎么可能!可恨，看我神通，解尸法!#G又是这招！又被她跑掉了！";
        }
        return true;
    }
    if (scriptPath.find("称谓14_三打白骨精_2") != std::string::npos)
    {
        if (Progress(rid, kQ14Bone) == 8)
        {
            SetProgress(rid, kQ14Bone, 9);
            SetTalk(rid, kQ14Bone, 0);
            RoleAddExp(role, 4851000);
            AddMasterExp(role, 10000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到4851000点经验，10000两师贡。#G算你行，哼，看我解尸法，你还能看出我的化身吗? ?哈哈哈。#G.......居然被他逃走了！";
        }
        return true;
    }
    if (scriptPath.find("称谓14_三打白骨精.lua") != std::string::npos)
    {
        if (Progress(rid, kQ14Bone) == 7)
        {
            SetProgress(rid, kQ14Bone, 8);
            SetTalk(rid, kQ14Bone, 0);
            ItemStore::AddNamed(rid, "照妖镜", 1);
            RoleAddExp(role, 9800000);
            AddMasterExp(role, 60000);
            std::string err;
            RoleSaveData(role, &err);
            if (chat) *chat += "#Y你得到9800000点经验，60000两师贡和照妖镜。#G想不到这疯牛怪这么横，废这老半天劲才搞定，这个李靖还真会派差事，不过好歹拿到了照妖镜，赶紧去白骨山吧。";
        }
        return true;
    }
    return false;
}

void PendingTargets(long long roleId, int mapId, std::vector<TargetNpc>* out)
{
    out->clear();
    // ---------------- 早期 9 条动态补刷已全部取消（lua npc.lua 里都是固定 NPC）----------------
    //   ★ 之前这些条目的「地图号」写错了，不是外形问题：lua 表/lua 剧情文本都指向别的图，逐条订正如下：
    //     食婴鬼     lua 剧情「大唐境内的一个洞窟」→ 1160 野外山洞(22,12)   1110(95,14) 踩点进洞可达
    //     初江王     lua 剧情「地府阎王殿」        → 1627 阎王殿(44,31)     1122(22,20) 踩点可达
    //     抢经的黑熊 lua 剧情「寺外黑熊精」        → 1110 大唐境内(325,26)   （原来误刷在 1193 金山寺外）
    //     山贼之灵   lua 剧情「大雁塔六层(50,56)」 → 1090 大雁塔六层(50,56)  1008(133,63) 踩点可达
    //     绝地魔     lua 剧情「地狱迷宫」          → 1127 地狱迷宫二层(22,23) 1129(19,46) 踩点可达
    //                （称谓5 抢紫青宝剑 / 坐骑5 抢混沌神珠 共用这一个 NPC，按进度各自接管）
    //     沙和尚     lua 剧情「流沙河」            → 1173 大唐边境(81,160)   （原来误刷在死牢 1175）
    //     野山妖/山鬼/鸿蒙老祖 lua 剧情「蟠桃园」  → 1217 蟠桃园后(17,195 / 9,132 / 26,200)
    //                                             1198(62,36) 踩点进蟠桃园后
    //     琼芝草苗   lua「玩家:切换地图(1100,31,23)」→ 1100 圣殿(28,29)      1092(211,94) 踩点可达
    //   这些固定 NPC 的点击由 OnNpcDialog 按「名字+进度」接管，无需再刷。

    // ---------------- 十二称：四圣戏禅心 ----------------
    //   琼芝草苗在 lua 里是 1100 圣殿的固定 NPC（lua: 玩家:切换地图(1100,31,23) 之后点它），不再补刷
    // 十三称：人参果树（五庄观后园 101379→1379 无常驻 NPC）
    // 十四称：三打白骨精（白骨山 101300→1300 / 白骨洞 101301→1301）
    {
        const int p = Progress(roleId, kQ14Bone);
        if (mapId == 1474 && (p == 17 || p == 19))
            out->push_back({ "嫦娥", 3017, 1474, 24, 65,
                             "scripts/task/称谓剧情/称谓14_三打白骨精.lua" });
    }
    // 坐骑一：信字当头 —— NPC 全是地图固定 NPC（冰熊守卫在灵兽村 1349、麒麟村长在村长屋 1369、
    // 贾有钱在洛阳 1260），不再动态刷，只做对话/战斗/取物判定
    {
        const int p = Progress(roleId, kQ15Mount1);
        (void)p;
    }
    // 坐骑二：御马小仙甲乙丙丁戊 —— lua 就是 map:添加NPC 的动态事件怪（御马监 1199 随机坐标、
    // 每 1800 秒换位），属于「少部分需要动态刷」的情况；其余 NPC 都是地图固定 NPC
    if (mapId == 1199 && Progress(roleId, kQ15Mount2) == 8)
    {
        static const TargetNpc kYuma[5] = {
            { "御马小仙甲", 46, 1199,  62,  38, "scripts/task/坐骑剧情/坐骑2_惩恶扬善.lua" },
            { "御马小仙乙", 46, 1199,  96,  74, "scripts/task/坐骑剧情/坐骑2_惩恶扬善.lua" },
            { "御马小仙丙", 46, 1199, 132,  98, "scripts/task/坐骑剧情/坐骑2_惩恶扬善.lua" },
            { "御马小仙丁", 46, 1199, 158,  56, "scripts/task/坐骑剧情/坐骑2_惩恶扬善.lua" },
            { "御马小仙戊", 46, 1199,  84, 100, "scripts/task/坐骑剧情/坐骑2_惩恶扬善.lua" },
        };
        for (int i = 0; i < 5; ++i)
        {
            if (GetNum(roleId, kQ15Mount2, YumaKey(kYuma[i].name)) != 0) continue;  // 已找过的不再刷
            out->push_back(kYuma[i]);
        }
    }
    // 坐骑四：洛阳五人里的「雷小二」在 NPC 表里不存在（其余四人都是固定 NPC：
    //   胡大力 362,205 / 何小姐 97,30 / 满堂春 335,62 在 1236；小香玉 19,11 在 1253 暖玉轩），
    //   只有他需要补刷（补刷点取洛阳城空地）。
    if (mapId == 1236)
    {
        const int p = Progress(roleId, kQ15Mount4);
        if (p == 4 || p == 8 || p == 11)
            out->push_back({ "雷小二", 2005, 1236, 240, 150, "" });
    }
    // 坐骑五：只有「财神」（lua 详情内的 001238|26|9，洛阳钱庄 1238）与「花苗」
    //   （桃花仙身边的种花目标，跟 1217 蟠桃园后）不在 NPC 表里；玄武长老/五虎/幽冥地鬼/镇元大仙/
    //   王母娘娘/桃花仙/东海龙王/马面/绝地魔/黄火牛 全是固定 NPC。
    if (mapId == 1238 && Progress(roleId, M5QGold) == 0)
        out->push_back({ "财神", 3086, 1238, 26, 9, "" });
    if (mapId == 1217 && Progress(roleId, M5QWood) == 3)
        out->push_back({ "花苗", 3061, 1217, 88, 188, "" });
}

// 坐骑五「烈焰神珠」的 lua 是 任务:任务触发暗雷（玩家在白骨山 101300 走格时 30% 换成赤焰妖战）。
//   本引擎白骨山（1300）在 war\野怪.lua 里没有野怪组，走不到野怪结算，故这里在「进入白骨山」时
//   做同样的 30% 判定并直接结算（赤焰妖阵容仍可在 NpcBattleTpl 用 GDXY2_WARBATTLE 验证）。
// 走格暗雷（lua 任务:任务触发暗雷）：由 main 在「停下结算」时调用，命中才进剧情战斗
//   坐骑五「烈焰神珠」：白骨山 101300→1300 走格，30% 触发 war\坐骑剧情\坐骑5_赤焰妖.lua（10 敌）
//   与 lua 一致：先判「任务触发暗雷」，没命中才走普通野怪（普通野怪里本来就有赤焰妖/喷火牛/麒麟兽）
bool TryStepAmbush(RoleInfo& role, int mapId, std::string* script, std::string* popup)
{
    const long long rid = Rid(role);
    const bool force = std::getenv("GDXY2_AMBALWAYS") != 0;   // 自检：绕过 30% 概率/进度，仅测试用
    if (mapId == 1300 && (force || Progress(rid, M5QFire) == 2))
    {
        if (force || std::rand() % 100 < 30)
        {
            if (popup) *popup += "#R这些赤焰妖体内似乎含有一种特殊的火焰！";
            if (script) *script = "scripts/war/坐骑剧情/坐骑5_赤焰妖.lua";
            return true;
        }
    }
    return false;
}

void OnEnterMap(RoleInfo& role, int mapId, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    (void)rid; (void)mapId; (void)chat; (void)popup;
    // 坐骑五「烈焰神珠」改走真暗雷战斗（见 TryStepAmbush），进图不再直接结算
}

// 灵兽降世（lua task\坐骑剧情\灵兽降世.lua）：北俱芦洲野怪战斗胜利 → 进度 +10
//   进度 >= 50 必孵化；进度 >= 10 时按 进度*0.02 的几率孵化
void OnWildBattleWin(RoleInfo& role, int mapId, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    // 坐骑五「烈焰神珠」已改为真暗雷战斗（TryStepAmbush → war\坐骑剧情\坐骑5_赤焰妖.lua），
    //   普通野怪胜利后不再直接发珠，故这里没有该段逻辑。
    if (!QuestStore::HasQuest(rid, kQ15Spirit)) return;
    if (mapId != 1174) return;   // 北俱芦洲
    const int p = Progress(rid, kQ15Spirit) + 10;
    SetNum(rid, kQ15Spirit, "进度", p);
    bool hatched = false;
    if (p >= 50) hatched = true;
    else if (p >= 10)
    {
        const double chance = p * 0.02;
        const double roll = (double)(std::rand() % 10000) / 10000.0;
        if (roll <= chance) hatched = true;
    }
    if (hatched)
    {
        LuaValue d;
        if (QuestStore::ReadData(rid, kQ15Spirit, &d))
        {
            d.Set(U("孵蛋成功"), LuaValue::Bool(true));
            QuestStore::WriteData(rid, kQ15Spirit, d);
        }
        if (popup) *popup += "#R恭喜你！你的灵兽蛋已经成功孵化了，赶快去释放它吧！";
        Log("[SPIRIT] 灵兽蛋孵化成功（进度 %d）\n", p);
    }
    else if (p >= 10)
    {
        if (popup) *popup += "#R你的灵兽蛋吸纳了妖魔的元气，似乎快要孵化出来了！";
    }
    Log("[SPIRIT] 灵兽降世进度 %d\n", p);
}

} // namespace StoryQuest

namespace StoryQuest
{
void DebugForceFirstDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("一称_飞贼"));
    SetGuideFlag(rid, U("一称_食婴鬼"));
    SetGuideFlag(rid, U("一称_手下"));
    SetGuideFlag(rid, U("一称_小孩"));
    CheckFirstTitle(role, rid, chat, popup);
}
void DebugForceSecondDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("二称_定魂珠"));
    SetGuideFlag(rid, U("二称_水陆"));
    SetGuideFlag(rid, U("二称_心经"));
    CheckSecondTitle(role, rid, chat, popup);
}
void DebugForceThirdDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("三称_春三十娘"));
    SetGuideFlag(rid, U("三称_山贼"));
    SetGuideFlag(rid, U("三称_夜光珠"));
    SetGuideFlag(rid, U("三称_仙露"));
    CheckThirdTitle(role, rid, chat, popup);
}
void DebugForceFourthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("四称_天兵"));
    SetGuideFlag(rid, U("四称_琉璃"));
    SetGuideFlag(rid, U("四称_摄魂鬼"));
    SetGuideFlag(rid, U("四称_八戒"));
    CheckFourthTitle(role, rid, chat, popup);
}
void DebugForceFifthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("五称_名菜"));
    SetGuideFlag(rid, U("五称_玉酒"));
    SetGuideFlag(rid, U("五称_紫霞"));
    CheckFifthTitle(role, rid, chat, popup);
}
void DebugForceSixthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("六称_孽缘"));
    SetGuideFlag(rid, U("六称_老君"));
    SetGuideFlag(rid, U("六称_思情"));
    SetGuideFlag(rid, U("六称_妖尸"));
    CheckSixthTitle(role, rid, chat, popup);
}
void DebugForceSeventhDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("七称_神鞭"));
    SetGuideFlag(rid, U("七称_唐僧"));
    CheckSeventhTitle(role, rid, chat, popup);
}
void DebugForceEighthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("八称_妙法"));
    SetGuideFlag(rid, U("八称_金箍"));
    CheckEighthTitle(role, rid, chat, popup);
}
void DebugForceNinthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("九称_白虎"));
    SetGuideFlag(rid, U("九称_悟空"));
    SetGuideFlag(rid, U("九称_山妖"));
    CheckNinthTitle(role, rid, chat, popup);
}
void DebugForceTenthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("十称_悟空"));
    CheckTenthTitle(role, rid, chat, popup);
}
void DebugForceEleventhDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("十一称_宝物"));
    SetGuideFlag(rid, U("十一称_紫霞"));
    SetGuideFlag(rid, U("十一称_武士"));
    CheckEleventhTitle(role, rid, chat, popup);
}
void DebugAddMasterExp(RoleInfo& role, int n, std::string* chat)
{
    AddMasterExp(role, n);
    if (chat) *chat += "#G师贡 +" + std::to_string(n);
}
void DebugForceTwelfthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("十二称_度亡"));
    SetGuideFlag(rid, U("十二称_身世"));
    SetGuideFlag(rid, U("十二称_老妇"));
    CheckTwelfthTitle(role, rid, chat, popup);
}
void DebugForceThirteenthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("十三称_路上"));
    SetGuideFlag(rid, U("十三称_偷吃"));
    CheckThirteenthTitle(role, rid, chat, popup);
}
void DebugForceFourteenthDone(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    SetGuideFlag(rid, U("十四称_完成"));
    CheckFourteenthTitle(role, rid, chat, popup);
}

// 自检：GDXY2_QUEST_SET=<任务名>|<键>|<值>（仅调试，用来把某任务摆到「待交物品」的进度）
void DebugSetQuestNum(RoleInfo& role, const std::string& quest,
                      const std::string& key, int value)
{
    DebugSetQuestNumRaw(Rid(role), quest, key, value);
}
int DebugGetQuestNum(RoleInfo& role, const std::string& quest,
                     const std::string& key)
{
    const long long rid = Rid(role);
    LuaValue d;
    if (!QuestStore::ReadData(rid, quest, &d)) return -1;
    return (int)d[U(key.c_str())].AsNum();
}
}


