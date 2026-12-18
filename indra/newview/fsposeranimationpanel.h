/**
 * @file fsposeranimationpanel.h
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

#ifndef FS_POSERANIMATIONPANEL_H
#define FS_POSERANIMATIONPANEL_H

#include "fsposeranimationplayer.h"
#include "lluuid.h"

#include <functional>
#include <string>
#include <vector>

class LLButton;
class LLMultiSliderCtrl;
class LLPanel;
class LLUICtrl;
class LLVOAvatar;

/// <summary>
/// Connects the animation panel controls (defined in floater_fs_poser.xml) to an FSPoseAnimationPlayer.
/// </summary>
/// <remarks>
/// Owns the animation. Knows nothing of the floater: what it needs from the poser it asks through Host.
/// </remarks>
class FSPoserAnimationPanel
{
public:
    struct Host
    {
        /// Gets the avatar being posed that we are allowed to animate, or nullptr.
        std::function<LLVOAvatar*()> getTargetAvatar;
        /// Gets whether the poser is working from zero-based rotations.
        std::function<bool()> isSavingToBvh;
        /// Gets the name the user has typed to save under (it may be empty).
        std::function<std::string()> getExportName;
        /// Gets the full path to export to, for a name and an extension such as ".anim". Creates the folder if needed.
        std::function<std::string(const std::string&, const std::string&)> getExportPath;
        /// Writes the animation as BVH. Returns true if it was written.
        std::function<bool(const std::string&, LLVOAvatar*, const FSPoseAnimation&)> writeBvh;
    };

    /// <summary>
    /// Finds and binds the controls.
    /// </summary>
    /// <param name="animationPanel">The panel holding the timelines and transport.</param>
    /// <param name="exportPanel">The panel holding priority and ease settings.</param>
    /// <param name="animator">The poser's animator; must outlive this.</param>
    /// <param name="host">What we need from the poser.</param>
    FSPoserAnimationPanel(LLPanel* animationPanel, LLPanel* exportPanel, FSPoserAnimator& animator, Host host);

    /// <summary>
    /// Brings every control up to date with the animation. Call when the panel is shown.
    /// </summary>
    void refresh();

    /// <summary>
    /// Advances playback. Call each frame while the panel is visible.
    /// </summary>
    void update();

    /// <summary>
    /// Stops playback, if playing.
    /// </summary>
    void stopPlayback();

    /// <summary>
    /// Whether the animation has any keys, which is when there is anything to save.
    /// </summary>
    bool hasKeys() const { return !mPlayer.animation().isEmpty(); }

    /// <summary>
    /// Gets the whole animation, to save alongside a pose.
    /// </summary>
    LLSD getProjectData() const { return mPlayer.saveProject(); }

    /// <summary>
    /// Replaces the animation with one saved by getProjectData(), and updates the controls. Does not move the avatar.
    /// </summary>
    /// <returns>True if it was loaded.</returns>
    bool setProjectData(const LLSD& project);

private:
    /// The controls of one bone-group tab.
    struct TrackUi
    {
        S32                      trackIndex{ -1 };
        LLMultiSliderCtrl*       keys{ nullptr };
        LLUICtrl*                keyTime{ nullptr };
        std::vector<std::string> sliderNames;
        S32                      selectedKey{ -1 };

        // The slider control puts a key where the pointer is, not where it was grabbed, so a bare click would shift it.
        // So we remember where the key and the pointer were when the button went down, and move the key by how far the pointer travels.
        std::string dragSliderName;
        F32         dragKeyTime{ 0.f };
        F32         dragPointerTime{ 0.f };
        bool        dragActive{ false };
    };

    /// The most keys one timeline can show.
    static constexpr S32 MAX_KEYS_PER_TRACK = FSPoseAnimTrack::MAX_KEYS;

    void bindTrack(LLPanel* animationPanel, S32 uiIndex, const char* panelName, const char* trackName);
    void bindSettings(LLPanel* animationPanel, LLPanel* exportPanel);
    void bindTransport(LLPanel* animationPanel);

    void refreshTrack(TrackUi& ui);
    void refreshOverview();
    void refreshSettings();
    void fillSliders(LLMultiSliderCtrl* slider, std::vector<std::string>& names, const char* prefix, const std::vector<F32>& times);

    void onAddKey(S32 uiIndex);
    void onUpdateKey(S32 uiIndex);
    void onCloneKey(S32 uiIndex);
    void onDeleteKey(S32 uiIndex);
    void onKeyTimeChanged(S32 uiIndex);
    void onKeyDragged(S32 uiIndex);
    void onKeyReleased(S32 uiIndex);
    void onTimelineMouseDown(S32 uiIndex, S32 x, S32 y);
    void onTimelineMouseUp(S32 uiIndex, S32 x, S32 y);
    void onPlayheadChanged();
    void onPlay();
    void onGoTo(bool toEnd);
    void onNew();
    void onExport();
    void doExport(const std::string& path, bool asAnim);

    void selectKey(TrackUi& ui, S32 keyIndex);
    void movePlayhead(F32 time, bool applyToAvatar);
    F32  getPlayheadTime() const;
    S32  getSliderKeyIndex(const TrackUi& ui) const;
    void setStatus(const std::string& status);

    FSPoseAnimationPlayer mPlayer;
    Host                  mHost;

    std::vector<TrackUi> mTracks;

    LLMultiSliderCtrl*       mPlayhead{ nullptr };
    LLMultiSliderCtrl*       mOverview{ nullptr };
    std::vector<std::string> mOverviewNames;
    LLUICtrl*                mEndTimeLabel{ nullptr };
    LLUICtrl*                mStatusText{ nullptr };
    LLUICtrl*                mLengthSpnr{ nullptr };
    LLUICtrl*                mFpsSpnr{ nullptr };
    LLUICtrl*                mLoopCbx{ nullptr };
    LLUICtrl*                mLoopInSpnr{ nullptr };
    LLUICtrl*                mLoopOutSpnr{ nullptr };
    LLUICtrl*                mPrioritySpnr{ nullptr };
    LLUICtrl*                mEaseInSpnr{ nullptr };
    LLUICtrl*                mEaseOutSpnr{ nullptr };
    LLUICtrl*                mFormatCombo{ nullptr };

    LLUUID mPlayingAvatarId;
    bool   mRefreshing{ false }; ///< true while we set controls ourselves, so their callbacks do nothing
};

#endif // FS_POSERANIMATIONPANEL_H
