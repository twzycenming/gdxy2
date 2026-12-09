#pragma once

// ==================================================================
//  战斗音效（Lua 资源\声音.lua）
//    动作音效(id, act) -> sound/char/%04d/%s.wav
//        act 取 attack / magic / die / hit / defend
//    技能音效(id)      -> sound/effect/%04d.wav   （id = 技能.特效）
//  素材直接读解包目录，不依赖 WDF；mixer 由 main.cpp 的 Mix_OpenAudio 打开。
// ==================================================================
namespace BattleSfx
{
    // 播放某个外形的动作音效；shape<=0 或文件缺失时静默跳过
    void PlayChar(int shape, const char* act);

    // 播放技能特效音效（加载 wav 后播放，同一份缓存重复用）
    void PlayEffect(int id);

    // 技能音效（Lua 资源\声音.lua:83 技能音效 -> sound/magic/<id>.wav）：
    //   先找 sound/magic/，没有就退回 sound/effect/（本资源包里 magic 目录缺失）
    void PlayMagic(int id);

    // 播放 addon 动画自带音效（Lua 资源\声音.lua:67 动画音效 -> sound/addon/<name>.wav）
    //   逃跑 esc_ok / esc_fail、气血 add_hp、魔法 add_mp 等都走这条
    void PlayAddon(const char* name);

    // 释放所有缓存（离开战斗时调用）
    void Clear();

    void SetEnabled(bool on);
    bool Enabled();
}
