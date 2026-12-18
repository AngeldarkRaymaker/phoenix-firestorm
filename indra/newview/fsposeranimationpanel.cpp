/**
 * @file fsposeranimationpanel.cpp
 * @brief The poser's keyframe animation panel: timelines, keyframe editing and playback controls.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (c) 2026 Angeldark Raymaker @ Second Life
 * Copyright (c) 2026 Frankk Parisi @ Second Life
 *
 * The keyframe editing workflow is derived from the Poser Animator work of Frankk Parisi.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * The Phoenix Firestorm Project, Inc., 1831 Oakwood Drive, Fairmont, Minnesota 56031-3225 USA
 * http://www.firestormviewer.org
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "fsposeranimationpanel.h"

#include "fsposeranimationexport.h"

#include "llbutton.h"
#include "lldir.h"
#include "llfile.h"
#include "llnotificationsutil.h"
#include "llviewercontrol.h"
#include "llmultisliderctrl.h"
#include "llpanel.h"
#include "lluictrl.h"
#include "llvoavatar.h"

#include <algorithm>

namespace
{
    /// The bone-group tabs, in the order the XUI declares them: the panel's name and the track it edits.
    struct TrackTab
    {
        const char* panelName;
        const char* trackName;
    };

    const TrackTab TRACK_TABS[] = {
        { "anim_track_body", "Body" },
        { "anim_track_face", "Face" },
        { "anim_track_hands", "Hands" },
        { "anim_track_misc", "Misc" },
    };

    const char* const KEY_SLIDER_PREFIX      = "k";
    const char* const OVERVIEW_SLIDER_PREFIX = "o";
}

FSPoserAnimationPanel::FSPoserAnimationPanel(LLPanel* animationPanel, LLPanel* exportPanel, FSPoserAnimator& animator, Host host) :
    mPlayer(animator),
    mHost(std::move(host))
{
    mPlayhead     = animationPanel->getChild<LLMultiSliderCtrl>("anim_playhead");
    mOverview     = animationPanel->getChild<LLMultiSliderCtrl>("anim_all_keys");
    mEndTimeLabel = animationPanel->getChild<LLUICtrl>("anim_end_time_label");
    mStatusText   = animationPanel->getChild<LLUICtrl>("anim_status_text");

    mTracks.reserve(std::size(TRACK_TABS)); // callbacks index into this, it must not move
    for (S32 index = 0; index < static_cast<S32>(std::size(TRACK_TABS)); ++index)
        bindTrack(animationPanel, index, TRACK_TABS[index].panelName, TRACK_TABS[index].trackName);

    bindSettings(animationPanel, exportPanel);
    bindTransport(animationPanel);

    mPlayhead->setCommitCallback([this](LLUICtrl*, const LLSD&) { onPlayheadChanged(); });

    refresh();
    setStatus("Pose, then Add Key");
}

void FSPoserAnimationPanel::bindTrack(LLPanel* animationPanel, S32 uiIndex, const char* panelName, const char* trackName)
{
    LLPanel* trackPanel = animationPanel->getChild<LLPanel>(panelName);

    TrackUi ui;
    ui.trackIndex = mPlayer.animation().findTrackByName(trackName);
    ui.keys       = trackPanel->getChild<LLMultiSliderCtrl>("anim_track_keys");
    ui.keyTime    = trackPanel->getChild<LLUICtrl>("anim_key_time_spinner");
    mTracks.push_back(ui);

    LLMultiSliderCtrl* keys = ui.keys;
    keys->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onKeyDragged(uiIndex); });
    keys->setSliderMouseUpCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onKeyReleased(uiIndex); });
    keys->setMouseDownCallback([this, uiIndex](LLUICtrl*, S32 x, S32 y, MASK) { onTimelineMouseDown(uiIndex, x, y); });
    keys->setMouseUpCallback([this, uiIndex](LLUICtrl*, S32 x, S32 y, MASK) { onTimelineMouseUp(uiIndex, x, y); });

    ui.keyTime->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onKeyTimeChanged(uiIndex); });
    trackPanel->getChild<LLButton>("anim_add_key_button")->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onAddKey(uiIndex); });
    trackPanel->getChild<LLButton>("anim_update_key_button")->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onUpdateKey(uiIndex); });
    trackPanel->getChild<LLButton>("anim_clone_key_button")->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onCloneKey(uiIndex); });
    trackPanel->getChild<LLButton>("anim_delete_key_button")->setCommitCallback([this, uiIndex](LLUICtrl*, const LLSD&) { onDeleteKey(uiIndex); });
}

void FSPoserAnimationPanel::bindSettings(LLPanel* animationPanel, LLPanel* exportPanel)
{
    mLengthSpnr  = animationPanel->getChild<LLUICtrl>("anim_length_spinner");
    mFpsSpnr     = animationPanel->getChild<LLUICtrl>("anim_fps_spinner");
    mLoopCbx     = animationPanel->getChild<LLUICtrl>("anim_loop_checkbox");
    mLoopInSpnr  = animationPanel->getChild<LLUICtrl>("anim_loop_in_spinner");
    mLoopOutSpnr = animationPanel->getChild<LLUICtrl>("anim_loop_out_spinner");
    mPrioritySpnr = exportPanel->getChild<LLUICtrl>("anim_priority_spinner");
    mEaseInSpnr   = exportPanel->getChild<LLUICtrl>("anim_ease_in_spinner");
    mEaseOutSpnr  = exportPanel->getChild<LLUICtrl>("anim_ease_out_spinner");
    mFormatCombo  = exportPanel->getChild<LLUICtrl>("anim_export_format_combo");

    mLengthSpnr->setCommitCallback(
        [this](LLUICtrl*, const LLSD&)
        {
            if (mRefreshing)
                return;
            mPlayer.animation().setLength(static_cast<F32>(mLengthSpnr->getValue().asReal()));
            refresh();
        });
    mFpsSpnr->setCommitCallback(
        [this](LLUICtrl*, const LLSD&)
        {
            if (mRefreshing)
                return;
            mPlayer.animation().setFps(static_cast<F32>(mFpsSpnr->getValue().asReal()));
            refreshSettings();
        });

    auto onLoopChanged = [this](LLUICtrl*, const LLSD&)
    {
        if (mRefreshing)
            return;
        mPlayer.animation().setLoop(mLoopCbx->getValue().asBoolean(), static_cast<F32>(mLoopInSpnr->getValue().asReal()),
                                    static_cast<F32>(mLoopOutSpnr->getValue().asReal()));
        refreshSettings();
    };
    mLoopCbx->setCommitCallback(onLoopChanged);
    mLoopInSpnr->setCommitCallback(onLoopChanged);
    mLoopOutSpnr->setCommitCallback(onLoopChanged);

    mPrioritySpnr->setCommitCallback(
        [this](LLUICtrl*, const LLSD&)
        {
            if (mRefreshing)
                return;
            mPlayer.animation().setPriority(mPrioritySpnr->getValue().asInteger());
            refreshSettings();
        });
    auto onEaseChanged = [this](LLUICtrl*, const LLSD&)
    {
        if (mRefreshing)
            return;
        mPlayer.animation().setEase(static_cast<F32>(mEaseInSpnr->getValue().asReal()), static_cast<F32>(mEaseOutSpnr->getValue().asReal()));
        refreshSettings();
    };
    mEaseInSpnr->setCommitCallback(onEaseChanged);
    mEaseOutSpnr->setCommitCallback(onEaseChanged);

    animationPanel->getChild<LLButton>("anim_new_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onNew(); });
    exportPanel->getChild<LLButton>("anim_export_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onExport(); });
}

void FSPoserAnimationPanel::bindTransport(LLPanel* animationPanel)
{
    animationPanel->getChild<LLButton>("anim_play_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onPlay(); });
    animationPanel->getChild<LLButton>("anim_stop_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { stopPlayback(); });
    animationPanel->getChild<LLButton>("anim_to_start_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onGoTo(false); });
    animationPanel->getChild<LLButton>("anim_to_end_button")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onGoTo(true); });
}

// ---------------------------------------------------------------------------------------------------------------------
// Keeping the controls in step with the animation
// ---------------------------------------------------------------------------------------------------------------------

void FSPoserAnimationPanel::refresh()
{
    refreshSettings();
    mPlayhead->setMaxValue(mPlayer.animation().getLength());
    for (TrackUi& ui : mTracks)
        refreshTrack(ui);
    refreshOverview();
}

void FSPoserAnimationPanel::refreshSettings()
{
    const FSPoseAnimSettings& settings = mPlayer.animation().getSettings();

    mRefreshing = true;
    mLengthSpnr->setValue(settings.length);
    mFpsSpnr->setValue(settings.fps);
    mLoopCbx->setValue(settings.loop);
    mLoopInSpnr->setValue(settings.loopIn);
    mLoopOutSpnr->setValue(settings.loopOut);
    mPrioritySpnr->setValue(settings.priority);
    mEaseInSpnr->setValue(settings.easeIn);
    mEaseOutSpnr->setValue(settings.easeOut);
    mEndTimeLabel->setValue(llformat("%.1fs", settings.length));
    mRefreshing = false;
}

void FSPoserAnimationPanel::fillSliders(LLMultiSliderCtrl* slider, std::vector<std::string>& names, const char* prefix,
                                        const std::vector<F32>& times)
{
    // Not the control's own clear(): it never ends if no slider is current.
    for (const std::string& name : names)
        slider->deleteSlider(name);
    names.clear();

    for (size_t index = 0; index < times.size(); ++index)
    {
        const std::string name = prefix + std::to_string(index);
        if (slider->addSlider(times[index], name))
            names.push_back(name);
    }
}

void FSPoserAnimationPanel::refreshTrack(TrackUi& ui)
{
    const FSPoseAnimTrack* track = mPlayer.animation().getTrack(ui.trackIndex);
    if (!track)
        return;

    std::vector<F32> times;
    for (const FSPoseAnimKeyframe& key : track->getKeys())
        times.push_back(key.time);

    ui.keys->setMaxValue(mPlayer.animation().getLength());
    fillSliders(ui.keys, ui.sliderNames, KEY_SLIDER_PREFIX, times);

    if (ui.selectedKey >= 0 && ui.selectedKey < static_cast<S32>(ui.sliderNames.size()))
    {
        ui.keys->setCurSlider(ui.sliderNames[ui.selectedKey]);
    }
    else
    {
        ui.selectedKey = -1;
        ui.keys->resetCurSlider();
    }

    mRefreshing = true;
    ui.keyTime->setValue(ui.selectedKey >= 0 ? track->getKeys()[ui.selectedKey].time : 0.f);
    ui.keyTime->setEnabled(ui.selectedKey >= 0);
    mRefreshing = false;
}

void FSPoserAnimationPanel::refreshOverview()
{
    std::vector<F32> times;
    for (S32 index = 0; index < mPlayer.animation().getTrackCount(); ++index)
    {
        for (const FSPoseAnimKeyframe& key : mPlayer.animation().getTrack(index)->getKeys())
            times.push_back(key.time);
    }
    std::sort(times.begin(), times.end());

    mOverview->setMaxValue(mPlayer.animation().getLength());
    fillSliders(mOverview, mOverviewNames, OVERVIEW_SLIDER_PREFIX, times);
}

void FSPoserAnimationPanel::setStatus(const std::string& status)
{
    mStatusText->setValue(status);
}

// ---------------------------------------------------------------------------------------------------------------------
// Keyframe editing
// ---------------------------------------------------------------------------------------------------------------------

F32 FSPoserAnimationPanel::getPlayheadTime() const
{
    return mPlayhead->getCurSliderValue();
}

void FSPoserAnimationPanel::movePlayhead(F32 time, bool applyToAvatar)
{
    // from_event: moving it ourselves must not look like the user scrubbing
    mPlayhead->setCurSliderValue(time, true);

    if (applyToAvatar)
    {
        if (LLVOAvatar* avatar = mHost.getTargetAvatar())
            mPlayer.applyTime(avatar, getPlayheadTime());
    }
}

S32 FSPoserAnimationPanel::getSliderKeyIndex(const TrackUi& ui) const
{
    const auto found = std::find(ui.sliderNames.begin(), ui.sliderNames.end(), ui.keys->getCurSlider());
    return found == ui.sliderNames.end() ? -1 : static_cast<S32>(found - ui.sliderNames.begin());
}

void FSPoserAnimationPanel::selectKey(TrackUi& ui, S32 keyIndex)
{
    ui.selectedKey = keyIndex;
}

void FSPoserAnimationPanel::onAddKey(S32 uiIndex)
{
    TrackUi&    ui     = mTracks[uiIndex];
    LLVOAvatar* avatar = mHost.getTargetAvatar();
    if (!avatar)
    {
        setStatus("Start posing an avatar first");
        return;
    }
    stopPlayback();

    FSPoseAnimation&       animation = mPlayer.animation();
    const FSPoseAnimTrack* track     = animation.getTrack(ui.trackIndex);
    const F32              time      = getPlayheadTime();
    if (!track || (track->getKeyCount() >= MAX_KEYS_PER_TRACK && track->findKey(time) < 0))
    {
        setStatus("This group has the most keys it can show");
        return;
    }

    FSPoseAnimPose pose;
    if (!mPlayer.captureTrack(avatar, ui.trackIndex, mHost.isSavingToBvh ? mHost.isSavingToBvh() : false, pose))
        return;

    const S32 keyIndex = animation.setKey(ui.trackIndex, time, pose);
    if (keyIndex < 0)
    {
        setStatus("Could not add a key there");
        return;
    }

    selectKey(ui, keyIndex);
    refresh();
    setStatus(llformat("Key at %.2fs: %d joints", animation.getTrack(ui.trackIndex)->getKeys()[keyIndex].time, static_cast<S32>(pose.size())));
}

void FSPoserAnimationPanel::onUpdateKey(S32 uiIndex)
{
    TrackUi&    ui     = mTracks[uiIndex];
    LLVOAvatar* avatar = mHost.getTargetAvatar();
    if (!avatar)
    {
        setStatus("Start posing an avatar first");
        return;
    }
    if (ui.selectedKey < 0)
    {
        setStatus("Click a key to select it first");
        return;
    }
    stopPlayback();

    FSPoseAnimPose pose;
    if (!mPlayer.captureTrack(avatar, ui.trackIndex, mHost.isSavingToBvh ? mHost.isSavingToBvh() : false, pose))
        return;

    mPlayer.animation().replaceKeyJoints(ui.trackIndex, ui.selectedKey, pose);
    refresh();
    setStatus(llformat("Updated key: %d joints", static_cast<S32>(pose.size())));
}

void FSPoserAnimationPanel::onCloneKey(S32 uiIndex)
{
    TrackUi& ui = mTracks[uiIndex];
    if (ui.selectedKey < 0)
    {
        setStatus("Click a key to select it first");
        return;
    }
    stopPlayback();

    FSPoseAnimation&       animation = mPlayer.animation();
    const FSPoseAnimTrack* track     = animation.getTrack(ui.trackIndex);
    if (!track || ui.selectedKey >= track->getKeyCount())
        return;

    const FSPoseAnimKeyframe source = track->getKeys()[ui.selectedKey];
    const F32                time   = getPlayheadTime();
    if (fabsf(time - source.time) < FSPoseAnimTrack::MIN_KEY_SPACING)
    {
        setStatus("Move the playhead to where the copy should go");
        return;
    }
    if (track->findKey(time) >= 0)
    {
        setStatus("There is already a key at the playhead");
        return;
    }
    if (track->getKeyCount() >= MAX_KEYS_PER_TRACK)
    {
        setStatus("This group has the most keys it can show");
        return;
    }

    const S32 keyIndex = animation.setKey(ui.trackIndex, time, source.joints);
    if (keyIndex < 0)
    {
        setStatus("Could not add a key there");
        return;
    }

    selectKey(ui, keyIndex);
    refresh();
    setStatus(llformat("Cloned key to %.2fs", time));
}

void FSPoserAnimationPanel::onDeleteKey(S32 uiIndex)
{
    TrackUi& ui = mTracks[uiIndex];
    if (ui.selectedKey < 0)
    {
        setStatus("Click a key to select it first");
        return;
    }
    stopPlayback();

    mPlayer.animation().removeKey(ui.trackIndex, ui.selectedKey);
    ui.selectedKey = -1;
    refresh();
    setStatus("Key deleted");
}

void FSPoserAnimationPanel::onKeyTimeChanged(S32 uiIndex)
{
    if (mRefreshing)
        return;

    TrackUi& ui = mTracks[uiIndex];
    if (ui.selectedKey < 0)
        return;
    stopPlayback();

    const F32 time     = static_cast<F32>(ui.keyTime->getValue().asReal());
    const S32 newIndex = mPlayer.animation().moveKey(ui.trackIndex, ui.selectedKey, time);
    if (newIndex < 0)
        setStatus("Too close to another key");
    else
        ui.selectedKey = newIndex;

    refresh();
    if (newIndex >= 0)
        movePlayhead(mPlayer.animation().getTrack(ui.trackIndex)->getKeys()[newIndex].time, true);
}

void FSPoserAnimationPanel::onKeyDragged(S32 uiIndex)
{
    TrackUi&  ui    = mTracks[uiIndex];
    const S32 index = getSliderKeyIndex(ui);
    if (index < 0)
        return;

    stopPlayback();
    F32 time = ui.keys->getCurSliderValue(); // where the pointer is, for the control

    if (ui.dragSliderName == ui.keys->getCurSlider())
    {
        const F32 length    = mPlayer.animation().getLength();
        const F32 perPixel  = length / static_cast<F32>(llmax(1, ui.keys->getRect().getWidth()));
        const F32 travelled = time - ui.dragPointerTime;

        // A click wobbles the pointer a little. That is not a drag.
        if (!ui.dragActive && fabsf(travelled) < 3.f * perPixel)
        {
            ui.keys->setCurSliderValue(ui.dragKeyTime, true);
            return;
        }
        ui.dragActive = true;

        ui.keys->setCurSliderValue(llclamp(ui.dragKeyTime + travelled, 0.f, length), true);
        time = ui.keys->getCurSliderValue();
    }

    const S32 newIndex = mPlayer.animation().moveKey(ui.trackIndex, index, time);
    if (newIndex < 0)
        return;

    // Dragging past a neighbour re-orders the keys: keep our names in key order
    if (newIndex != index)
    {
        const std::string name = ui.sliderNames[index];
        ui.sliderNames.erase(ui.sliderNames.begin() + index);
        ui.sliderNames.insert(ui.sliderNames.begin() + newIndex, name);
    }
    ui.selectedKey = newIndex;

    mRefreshing = true;
    ui.keyTime->setValue(time);
    mRefreshing = false;
}

void FSPoserAnimationPanel::onKeyReleased(S32 uiIndex)
{
    TrackUi&  ui    = mTracks[uiIndex];
    const S32 index = getSliderKeyIndex(ui);
    ui.dragSliderName.clear();
    ui.dragActive = false;
    if (index < 0)
        return;

    selectKey(ui, index);
    const F32 time = mPlayer.animation().getTrack(ui.trackIndex)->getKeys()[index].time;
    refresh();
    movePlayhead(time, true);
}

void FSPoserAnimationPanel::onTimelineMouseDown(S32 uiIndex, S32 x, S32 y)
{
    stopPlayback();

    TrackUi& ui = mTracks[uiIndex];
    ui.dragSliderName.clear();
    ui.dragActive = false;

    // Which key, if any, is under the pointer? The control may not have chosen it yet.
    S32 pressed = -1;
    for (S32 index = 0; index < static_cast<S32>(ui.sliderNames.size()); ++index)
    {
        const LLRect thumb = ui.keys->getSliderThumbRect(ui.sliderNames[index]);
        if (x > thumb.mLeft && x < thumb.mRight)
        {
            pressed = index;
            break;
        }
    }

    if (pressed < 0)
    {
        // Clicking empty track would otherwise drag the last-used key there
        ui.keys->resetCurSlider();
        return;
    }

    const FSPoseAnimTrack* track = mPlayer.animation().getTrack(ui.trackIndex);
    if (!track || pressed >= track->getKeyCount())
        return;

    ui.dragSliderName  = ui.sliderNames[pressed];
    ui.dragKeyTime     = track->getKeys()[pressed].time;
    ui.dragPointerTime = ui.keys->getSliderValueFromPos(x, y);
}

void FSPoserAnimationPanel::onTimelineMouseUp(S32 uiIndex, S32 x, S32 y)
{
    TrackUi& ui = mTracks[uiIndex];
    if (!ui.keys->getCurSlider().empty())
        return; // released on a key, onKeyReleased() deals with that

    // empty space: move the playhead there, and no key is selected
    ui.selectedKey = -1;
    refreshTrack(ui);
    movePlayhead(ui.keys->getSliderValueFromPos(x, y), true);
}

// ---------------------------------------------------------------------------------------------------------------------
// Playback
// ---------------------------------------------------------------------------------------------------------------------

void FSPoserAnimationPanel::onPlayheadChanged()
{
    stopPlayback();
    if (LLVOAvatar* avatar = mHost.getTargetAvatar())
        mPlayer.applyTime(avatar, getPlayheadTime());
}

void FSPoserAnimationPanel::onPlay()
{
    LLVOAvatar* avatar = mHost.getTargetAvatar();
    if (!avatar)
    {
        setStatus("Start posing an avatar first");
        return;
    }
    if (mPlayer.animation().isEmpty())
    {
        setStatus("Add some keys first");
        return;
    }

    mPlayingAvatarId = avatar->getID();
    mPlayer.play(getPlayheadTime());
    setStatus("Playing");
}

void FSPoserAnimationPanel::onGoTo(bool toEnd)
{
    stopPlayback();
    movePlayhead(toEnd ? mPlayer.animation().getLength() : 0.f, true);
}

bool FSPoserAnimationPanel::setProjectData(const LLSD& project)
{
    stopPlayback();
    if (!mPlayer.loadProject(project))
    {
        setStatus("The saved animation could not be loaded");
        return false;
    }

    for (TrackUi& ui : mTracks)
        ui.selectedKey = -1;
    refresh();
    setStatus("Animation loaded");
    return true;
}

void FSPoserAnimationPanel::onNew()
{
    stopPlayback();
    mPlayer.newAnimation();
    for (TrackUi& ui : mTracks)
        ui.selectedKey = -1;
    refresh();
    setStatus("New animation");
}

// ---------------------------------------------------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------------------------------------------------

void FSPoserAnimationPanel::onExport()
{
    std::string name = mHost.getExportName ? mHost.getExportName() : std::string();
    LLStringUtil::trim(name);
    if (name.empty())
    {
        setStatus("Type a name in the box under the pose list");
        return;
    }
    if (mPlayer.animation().isEmpty())
    {
        setStatus("Add some keys first");
        return;
    }
    if (!mPlayer.rotationsAreFromRest())
    {
        // Deltas from a starting pose only mean something with that pose underneath them
        setStatus("Keys weren't from rest: tick 'Write BVH when saving', press New, re-key");
        return;
    }
    if (!mHost.getTargetAvatar())
    {
        setStatus("Start posing an avatar first");
        return;
    }

    const bool        asAnim = mFormatCombo->getValue().asString() == "anim";
    const std::string path   = mHost.getExportPath(name, asAnim ? ".anim" : ".bvh");

    if (!gDirUtilp->fileExists(path))
    {
        doExport(path, asAnim);
        return;
    }

    if (!gSavedSettings.getBOOL("FSPoserOnSaveConfirmOverwrite"))
    {
        doExport(path, asAnim);
        return;
    }

    LLSD args;
    args["POSE_NAME"] = name;
    LLNotificationsUtil::add("ConfirmPoserOverwrite", args, LLSD(),
                             [this, path, asAnim](const LLSD& notification, const LLSD& response)
                             {
                                 if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                                     doExport(path, asAnim);
                             });
}

void FSPoserAnimationPanel::doExport(const std::string& path, bool asAnim)
{
    // the avatar may have gone while the question was up
    LLVOAvatar* avatar = mHost.getTargetAvatar();
    if (!avatar)
    {
        setStatus("Start posing an avatar first");
        return;
    }

    if (gDirUtilp->fileExists(path))
        LLFile::remove(path);

    const std::string fileName = gDirUtilp->getBaseFileName(path);
    std::string       error;
    S32               fileSize = 0;
    bool              success  = false;
    if (asAnim)
    {
        success = FSPoseAnimationExport::writeAnim(mPlayer.animation(), avatar, path, fileSize, error);
    }
    else
    {
        success = mHost.writeBvh && mHost.writeBvh(path, avatar, mPlayer.animation());
        if (!success)
            error = "could not write the file";
    }

    if (success)
        setStatus(asAnim ? llformat("Saved %s (%d bytes)", fileName.c_str(), fileSize) : "Saved " + fileName);
    else
        setStatus("Export failed: " + error);
}

void FSPoserAnimationPanel::stopPlayback()
{
    if (!mPlayer.isPlaying())
        return;

    mPlayer.stop();
    setStatus("Stopped");
}

void FSPoserAnimationPanel::update()
{
    if (!mPlayer.isPlaying())
        return;

    LLVOAvatar* avatar = mHost.getTargetAvatar();
    if (!avatar || avatar->getID() != mPlayingAvatarId)
    {
        mPlayer.stop();
        setStatus("Stopped: no longer posing that avatar");
        return;
    }

    const bool stillPlaying = mPlayer.update(avatar);
    movePlayhead(mPlayer.getPlayTime(), false);
    if (!stillPlaying)
        setStatus("Finished");
}
