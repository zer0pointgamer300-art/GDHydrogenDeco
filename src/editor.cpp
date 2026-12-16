#include "editor.hpp"
#include <Geode/Geode.hpp>
#include <Geode/utils/crypto.hpp>
#include <Geode/cocos/kazmath/include/kazmath/GL/matrix.h>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <unordered_set>

namespace hydrogen::editor {
using namespace cocos2d;
using geode::cocos::CCArrayExt;
namespace {
using Objects = std::vector<GameObject*>;
using InUse = std::bitset<1000>;
using Managers = std::vector<GJEffectManager*>;

Managers managers(LevelEditorLayer* layer) {
    Managers result{layer->m_levelSettings->m_effectManager};
    if (auto p = layer->m_effectManager; p && p != result.front()) result.push_back(p);
    return result;
}

bool portal(int type, int id) {
    switch (GameObjectType(type)) {
        case GameObjectType::InverseGravityPortal: case GameObjectType::NormalGravityPortal:
        case GameObjectType::ShipPortal: case GameObjectType::CubePortal:
        case GameObjectType::InverseMirrorPortal: case GameObjectType::NormalMirrorPortal:
        case GameObjectType::BallPortal: case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal: case GameObjectType::UfoPortal:
        case GameObjectType::DualPortal: case GameObjectType::SoloPortal:
        case GameObjectType::WavePortal: case GameObjectType::RobotPortal:
        case GameObjectType::TeleportPortal: case GameObjectType::SpiderPortal:
        case GameObjectType::SwingPortal: case GameObjectType::GravityTogglePortal: return true;
        default: return (id >= 200 && id <= 203) || id == 1334;
    }
}

std::string digest(std::vector<std::string>& rows) {
    std::sort(rows.begin(), rows.end());
    geode::Sha256Hasher hash;
    for (auto const& row : rows) {
        hash.update(row);
        hash.update(";");
    }
    return hash.finish().toString();
}
std::string gameplay(LevelEditorLayer* layer, Layout* out = nullptr) {
    std::vector<std::string> rows;
    auto settings = layer->m_levelSettings;
    rows.push_back(fmt::format("song:{}:{}:{}:{}:{}",layer->m_level->m_songID,layer->m_level->m_audioTrack,
        settings->m_songOffset,int(settings->m_startSpeed),settings->m_guidelineString));
    for (auto obj : CCArrayExt<GameObject,false>(layer->m_objects)) {
        if (obj->m_editorLayer != 0) continue;
        auto pos = obj->getPosition();
        int type = int(obj->m_objectType);
        auto angle = obj->getRotationX();
        auto sx = obj->m_customScaleX, sy = obj->m_customScaleY;
        if (out) out->gameplay.push_back({obj->m_objectID,type,pos.x,pos.y,angle,sx,sy,portal(type,obj->m_objectID)});
        rows.push_back(fmt::format("{}:{:.2f}:{:.2f}:{:.2f}:{:.2f}:{:.2f}",obj->m_objectID,pos.x,pos.y,angle,sx,sy));
    }
    return digest(rows);
}

void reserve(InUse& used, int id) {
    if (id > 0 && id < int(used.size())) used.set(id);
}
void references(GameObject* obj, InUse& used, int protectedGroup = 0) {
    for (auto color : {obj->m_baseColor,obj->m_detailColor}) {
        if (!color) continue;
        reserve(used,color->m_colorID);
        reserve(used,color->m_defaultColorID);
    }
    reserve(used,obj->m_targetColor);
    if (auto effect = geode::cast::typeinfo_cast<EffectGameObject*>(obj)) {
        reserve(used,effect->m_copyColorID);
        // A pulse's target may be a color instead of a group.
        if (obj->m_objectID == 1006) reserve(used,effect->m_targetGroupID);
        if (protectedGroup) {
            require(effect->m_targetGroupID != protectedGroup && effect->m_centerGroupID != protectedGroup &&
                    effect->m_rotationTargetID != protectedGroup && effect->m_targetModCenterID != protectedGroup,
                    "Rollback group now referenced by another trigger");
        }
    }
}
void actionReferences(Managers const& effects, InUse& used, bool includeActions) {
    for (auto manager : effects) {
        int id = 0;
        for (auto action : manager->m_colorActionVector) {
            if (action) {
                if (includeActions) reserve(used,id);
                reserve(used,action->m_copyID);
            }
            ++id;
        }
    }
}

std::string stamp(LevelEditorLayer* layer, Objects const& objects) {
    std::vector<std::string> rows;
    for (auto obj : objects) rows.push_back(obj->getSaveString(layer));
    return digest(rows);
}

bool grouped(GameObject* obj, int id) {
    for (int i = 0; i < obj->m_groupCount; ++i)
        if (obj->getGroupID(i) == id) return true;
    return false;
}
bool isolated(GameObject* obj, int group) {
    return obj->m_editorLayer == aiLayer && obj->m_editorLayer2 == 0 &&
           obj->m_groupCount == 1 && obj->getGroupID(0) == group &&
           (obj->m_objectType == GameObjectType::Decoration || obj->m_objectID == colorTrigger);
}

bool paletteMatches(GJEffectManager* manager, Lease const& lease, std::vector<Color> const& colors) {
    if (lease.channels.size() != colors.size()) return false;
    for (size_t i = 0; i < colors.size(); ++i) {
        auto action = manager->m_colorActionVector.at(lease.channels[i]);
        auto const& c = colors[i];
        if (!action || action->m_copyID > 0 || action->m_playerColor > 0 ||
            action->m_blending != c.blending || action->m_toColor.r != c.rgb[0] ||
            action->m_toColor.g != c.rgb[1] || action->m_toColor.b != c.rgb[2]) return false;
    }
    return true;
}

void setPalette(Managers const& effects, Lease const& lease, std::vector<Color> const& palette) {
    for (auto manager : effects) {
        for (size_t i = 0; i < lease.channels.size(); ++i) {
            int id = lease.channels[i];
            if (palette.empty()) {
                if (manager->m_colorActionVector.at(id)) manager->removeColorAction(id);
            } else {
                auto const& c = palette.at(i);
                ccColor3B rgb{GLubyte(c.rgb[0]),GLubyte(c.rgb[1]),GLubyte(c.rgb[2])};
                auto action = ColorAction::create(rgb,c.blending,-1);
                require(action != nullptr, "GD could not create a color action");
                action->m_colorID = id;
                action->m_color = rgb;
                manager->setColorAction(action,id);
                manager->colorActionChanged(action);
            }
        }
    }
}

void remove(LevelEditorLayer* layer, Objects const& objects) {
    auto ui = layer->m_editorUI;
    for (auto obj : objects) {
        if (ui->m_selectedObject == obj || (ui->m_selectedObjects && ui->m_selectedObjects->containsObject(obj)))
            ui->deselectObject(obj);
        layer->removeObject(obj,true);
    }
}
void refresh(LevelEditorLayer* layer) {
    layer->dirtifyTriggers();
    layer->m_updateColorSprites = true;
    layer->updateVisibility(0);
    layer->m_editorUI->updateButtons();
}
struct LayerGuard {
    LevelEditorLayer* layer;
    short current = layer->m_currentLayer;
    bool keep = layer->m_keepEditorLayer;
    ~LayerGuard() {
        layer->m_currentLayer = current;
        layer->m_keepEditorLayer = keep;
    }
};

std::string positionKey(int id, double x, double y) {
    return fmt::format("{}:{}:{}",id,std::llround(x*100),std::llround(y*100));
}
bool matches(Objects const& live, Scene const& scene) {
    if (live.size() != scene.objects.size()) return false;
    std::vector<std::string> actual, expected;
    for (auto obj : live) actual.push_back(positionKey(obj->m_objectID,obj->getPositionX(),obj->getPositionY()));
    for (auto const& obj : scene.objects) expected.push_back(positionKey(obj.id,float(obj.x),float(obj.y)));
    std::sort(actual.begin(),actual.end());
    std::sort(expected.begin(),expected.end());
    return actual == expected;
}
}

void check(LevelEditorLayer* layer) {
    require(layer && LevelEditorLayer::get() == layer && layer->m_level && layer->m_objects &&
            layer->m_editorUI && layer->m_objectLayer && layer->m_levelSettings &&
            layer->m_levelSettings->m_effectManager, "Open the original editor to resume");
    require(layer->m_playbackMode == PlaybackMode::Not && !layer->m_playbackActive,
            "Stop playback or playtesting first");
}
std::string identity(LevelEditorLayer* layer) {
    auto level = layer->m_level;
    auto id = level->m_autoBackupID;
    if (id.empty()) id = fmt::format("{}:{}:{}:{}",level->m_levelName,level->m_levelIndex,
        level->m_songID,level->m_audioTrack);
    return geode::sha256(id).toString();
}
Layout scan(LevelEditorLayer* layer) {
    Layout result;
    result.fingerprint = gameplay(layer,&result);
    auto settings = layer->m_levelSettings;
    result.guidelines = settings->m_guidelineString;
    result.speed = int(settings->m_startSpeed);
    result.offset = settings->m_songOffset;
    result.song = layer->m_level->m_songID ? layer->m_level->m_songID : layer->m_level->m_audioTrack;
    auto size = CCDirector::sharedDirector()->getWinSize();
    auto center = layer->m_objectLayer->convertToNodeSpace({size.width/2,size.height/2});
    result.viewX = center.x;
    result.viewY = center.y;
    InUse used;
    for (auto obj : CCArrayExt<GameObject,false>(layer->m_objects)) references(obj,used);
    actionReferences(managers(layer),used,true);
    for (int id = 999; id > 0; --id)
        if (!used[id]) result.freeColors.push_back(id);
    return result;
}

std::vector<int> allocateGroups(LevelEditorLayer* layer, size_t count) {
    std::vector<int> result;
    std::unordered_set<int> exclude;
    for (auto obj : CCArrayExt<GameObject,false>(layer->m_objects)) {
        for (int i = 0; i < obj->m_groupCount; ++i) exclude.insert(obj->getGroupID(i));
        if (auto effect = geode::cast::typeinfo_cast<EffectGameObject*>(obj)) {
            exclude.insert(effect->m_targetGroupID);
            exclude.insert(effect->m_centerGroupID);
            exclude.insert(effect->m_rotationTargetID);
            exclude.insert(effect->m_targetModCenterID);
        }
    }
    while (result.size() < count) {
        int id = layer->getNextFreeGroupID(exclude);
        if (id <= 0 || id > 9999 || !exclude.insert(id).second) break;
        result.push_back(id);
    }
    return result;
}

std::string apply(LevelEditorLayer* layer, Edit const& edit, std::string const& fingerprint) {
    if (!fingerprint.empty()) require(gameplay(layer) == fingerprint, "Layer 0 changed during generation");
    require(!layer->isLayerLocked(aiLayer), "Unlock editor layer 10 first");
    auto effects = managers(layer);
    auto const& lease = edit.lease;
    Objects old;
    InUse used;
    for (auto obj : CCArrayExt<GameObject,false>(layer->m_objects)) {
        if (grouped(obj,lease.group)) {
            require(isolated(obj,lease.group), "Rollback group intersects a foreign object");
            old.push_back(obj);
        } else references(obj,used,lease.group);
    }
    actionReferences(effects,used,false);
    bool anyColor = false;
    for (int id : lease.channels) {
        require(!used.test(id), "Another object uses an AI color channel");
        for (auto manager : effects)
            anyColor |= manager->m_colorActionVector.at(id) != nullptr;
    }
    auto current = old.empty() ? std::string{} : stamp(layer,old);
    std::vector<Color> prior;
    for (auto const& rev : edit.history) {
        if ((old.empty() || rev.stamp == current) && paletteMatches(effects.front(),lease,rev.palette)) {
            prior = rev.palette;
            break;
        }
    }
    // A process may have been killed after insertion but before the receipt
    // reached disk. Only adopt an exact group, visual type, position and palette match.
    if (edit.pending && prior.empty() && !old.empty() && matches(old,edit.desired) &&
        paletteMatches(effects.front(),lease,edit.desired.palette)) return current;
    require((old.empty() && !anyColor) || !prior.empty(), "AI group or colors were edited. Refusing to overwrite.");
    if (edit.desired.objects.empty()) {
        if (!old.empty() || anyColor) {
            remove(layer,old);
            setPalette(effects,lease,{});
            refresh(layer);
        }
        return {};
    }
    if (!edit.pending && current == edit.expected && prior == edit.desired.palette) return current;

    // Stage the replacement while the previous group still exists. Neither
    // creation nor deletion enters GD's undo stack, which could resurrect IDs.
    Objects added;
    try {
        setPalette(effects,lease,edit.desired.palette);
        LayerGuard guard{layer};
        layer->m_currentLayer = aiLayer;
        layer->m_keepEditorLayer = true;
        auto result = layer->createObjectsFromString(edit.encoded,true,false);
        require(result != nullptr,"GD rejected the object string");
        for (auto obj : CCArrayExt<GameObject,false>(result)) added.push_back(obj);
        require(added.size() == edit.desired.objects.size(), "GD did not create all objects. Check level limits.");
        for (auto obj : added)
            require(isolated(obj,lease.group), "GD rejected geometry or layer isolation");
        require(matches(added,edit.desired), "GD changed object IDs or positions");
        layer->updateObjectColors(result);
    } catch (...) {
        remove(layer,added);
        setPalette(effects,lease,prior);
        refresh(layer);
        throw;
    }
    remove(layer,old);
    refresh(layer);
    return stamp(layer,added);
}

Pixels capture(LevelEditorLayer* layer, Frame const& frame, std::string const& fingerprint) {
    require(gameplay(layer) == fingerprint, "Layer 0 changed before capture");
    auto director = CCDirector::sharedDirector();
    auto win = director->getWinSize();
    auto factor = director->getContentScaleFactor();
    require(factor > 0 && win.width > 0 && win.height > 0, "No active editor viewport");
    auto target = CCRenderTexture::create(int(std::ceil(imageWidth/factor)),int(std::ceil(imageHeight/factor)));
    require(target && target->getSprite() && target->getSprite()->getTexture(), "Cannot create render texture");
    auto texture = target->getSprite()->getTexture();
    require(texture->getPixelsWide() >= imageWidth && texture->getPixelsHigh() >= imageHeight,
            "Render texture too small");
    Pixels pixels(imageWidth*imageHeight*4);
    auto camera = layer->m_objectLayer;
    struct Restore {
        LevelEditorLayer* layer;
        CCPoint position;
        float scale;
        short current;
        bool grid;
        ~Restore() {
            layer->m_objectLayer->setScale(scale);
            layer->m_objectLayer->setPosition(position);
            layer->m_currentLayer = current;
            if (layer->m_drawGridLayer) layer->m_drawGridLayer->setVisible(grid);
            layer->updateVisibility(0);
        }
    } restore{layer,camera->getPosition(),camera->getScale(),layer->m_currentLayer,
              layer->m_drawGridLayer && layer->m_drawGridLayer->isVisible()};
    float height = std::min(win.height,win.width*9/16);
    float width = height*16/9;
    float zoom = height / float(frame.height);
    layer->m_currentLayer = -1;
    camera->setScale(zoom);
    camera->setPosition({win.width/2 - float((frame.left+frame.right)/2)*zoom,
                         win.height/2 - float(frame.middleY)*zoom});
    layer->updateVisibility(0);
    if (layer->m_drawGridLayer) layer->m_drawGridLayer->setVisible(false);

    // Draw only world content. No popup, keyboard, status text or API key can
    // be captured. Crop the temporary viewport to 16:9 before reading pixels.
    auto bg = layer->m_background ? layer->m_background->getColor() : ccColor3B{0,0,0};
    target->beginWithClear(bg.r/255.f,bg.g/255.f,bg.b/255.f,1.f);
    glViewport(0,0,imageWidth,imageHeight);
    kmMat4 projection;
    kmMat4OrthographicProjection(&projection,(win.width-width)/2,(win.width+width)/2,
                                 (win.height-height)/2,(win.height+height)/2,-1024,1024);
    kmGLMatrixMode(KM_GL_PROJECTION);
    kmGLPushMatrix();
    kmGLLoadMatrix(&projection);
    kmGLMatrixMode(KM_GL_MODELVIEW);
    kmGLPushMatrix();
    kmGLLoadIdentity();
    camera->visit();
    glReadPixels(0,0,imageWidth,imageHeight,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    auto error = glGetError();
    kmGLPopMatrix();
    kmGLMatrixMode(KM_GL_PROJECTION);
    kmGLPopMatrix();
    kmGLMatrixMode(KM_GL_MODELVIEW);
    target->end();
    require(error == GL_NO_ERROR, "OpenGL screenshot readback failed");
    return pixels;
}
}
