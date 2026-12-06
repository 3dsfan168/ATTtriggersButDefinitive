#include <Geode/Geode.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/SetGroupIDLayer.hpp>
#include <Geode/modify/ShareLevelLayer.hpp>

using namespace geode::prelude;

#ifdef GEODE_IS_WINDOWS
using GDString = gd::string;
template <typename T>
using GDVector = gd::vector<T>;
#else
using GDString = std::string;
template <typename T>
using GDVector = std::vector<T>;
#endif

// Función auxiliar para ponerle su icono/etiqueta visual al trigger en el editor
void applyCustomTriggerVisuals(GameObject* obj, int triggerType, bool isPlatformer = true) {
    if (!obj) return;
    obj->removeChildByTag(9876);

    if (triggerType == 1) {
        obj->setColor({ 0, 255, 170 });
        auto badge = CCLabelBMFont::create("ATT", "bigFont.fnt");
        badge->setScale(0.32f);
        badge->setColor({ 180, 255, 220 });
        badge->setPosition({ obj->getContentSize().width / 2.f, obj->getContentSize().height / 2.f + 12.f });
        badge->setTag(9876);
        obj->addChild(badge, 10);
    } else if (triggerType == 2) {
        obj->setColor(isPlatformer ? ccColor3B{ 80, 255, 120 } : ccColor3B{ 80, 180, 255 });
        auto badge = CCLabelBMFont::create(isPlatformer ? "PLAT" : "CLAS", "bigFont.fnt");
        badge->setScale(0.30f);
        badge->setColor({ 255, 255, 255 });
        badge->setPosition({ obj->getContentSize().width / 2.f, obj->getContentSize().height / 2.f + 12.f });
        badge->setTag(9876);
        obj->addChild(badge, 10);
    }
}

// =========================================================
// 1. DATOS PERSONALIZADOS Y GUARDADO EN EL NIVEL (GameObject)
// =========================================================
class $modify(ATTGameObject, GameObject) {
    struct Fields {
        int m_attGroup = 0;         // ATT Group asignado al objeto
        int m_customTriggerType = 0;// 0 = Normal, 1 = ATT Trigger, 2 = Mode Switch Trigger
        int m_targetAttGroup = 0;   // Para ATT Trigger: qué ATT Group buscar
        int m_assignGroupID = 0;    // Para ATT Trigger: qué Group ID real asignar
        bool m_setPlatformer = true;// Para Mode Trigger: true = Plataforma, false = Clásico
    };

    GDString getSaveString(GJBaseGameLayer* layer) {
        auto str = GameObject::getSaveString(layer);
        auto f = m_fields.self();

        if (f->m_attGroup > 0) {
            str += fmt::format(",5001,{}", f->m_attGroup);
        }
        if (f->m_customTriggerType > 0) {
            str += fmt::format(",5002,{}", f->m_customTriggerType);
            str += fmt::format(",5003,{}", f->m_targetAttGroup);
            str += fmt::format(",5004,{}", f->m_assignGroupID);
            str += fmt::format(",5005,{}", f->m_setPlatformer ? 1 : 0);
        }
        return str;
    }

    static GameObject* objectFromVector(
        GDVector<GDString>& p0,
        GDVector<void*>& p1,
        GJBaseGameLayer* p2,
        bool p3
    ) {
        auto obj = GameObject::objectFromVector(p0, p1, p2, p3);
        if (!obj) return nullptr;

        auto attObj = static_cast<ATTGameObject*>(obj);
        auto f = attObj->m_fields.self();

        for (size_t i = 0; i + 1 < p0.size(); i += 2) {
            int key = numFromString<int>(std::string(p0[i])).unwrapOr(0);
            int val = numFromString<int>(std::string(p0[i + 1])).unwrapOr(0);

            if (key == 5001) f->m_attGroup = val;
            else if (key == 5002) f->m_customTriggerType = val;
            else if (key == 5003) f->m_targetAttGroup = val;
            else if (key == 5004) f->m_assignGroupID = val;
            else if (key == 5005) f->m_setPlatformer = (val == 1);
        }

        if (f->m_customTriggerType > 0) {
            applyCustomTriggerVisuals(obj, f->m_customTriggerType, f->m_setPlatformer);
        }

        return obj;
    }
};

// =========================================================
// 2. INDEXACIÓN DE ATT GROUPS Y MODO EN PARTIDA (GJBaseGameLayer)
// =========================================================
class $modify(ATTBaseGameLayer, GJBaseGameLayer) {
    struct Fields {
        std::unordered_map<int, std::vector<GameObject*>> m_attGroupMap;
        bool m_hasModContent = false;
    };

    void rebuildATTMap() {
        auto f = m_fields.self();
        f->m_attGroupMap.clear();
        f->m_hasModContent = false;

        if (!m_objects) return;

        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            auto attObj = static_cast<ATTGameObject*>(obj)->m_fields.self();
            if (attObj->m_attGroup > 0) {
                f->m_attGroupMap[attObj->m_attGroup].push_back(obj);
                f->m_hasModContent = true;
            }
            if (attObj->m_customTriggerType > 0) {
                f->m_hasModContent = true;
            }
        }
    }

    void assignRealGroupToATT(int attGroup, int realGroupID) {
        if (attGroup <= 0 || realGroupID <= 0) return;
        auto f = m_fields.self();

        auto it = f->m_attGroupMap.find(attGroup);
        if (it == f->m_attGroupMap.end()) return;

        for (auto* obj : it->second) {
            if (obj) {
                obj->addToGroup(realGroupID);
                this->addToGroup(obj, realGroupID, false);
            }
        }
    }

    void switchGameplayMode(bool toPlatformer) {
        if (!m_levelSettings) return;
        m_levelSettings->m_platformerMode = toPlatformer;

        if (m_player1) {
            m_player1->togglePlatformerMode(toPlatformer);
        }
        if (m_player2 && m_gameState.m_isDualMode) {
            m_player2->togglePlatformerMode(toPlatformer);
        }

        if (m_uiLayer) {
            m_uiLayer->togglePlatformerMode(toPlatformer);
        }
    }
};

class $modify(PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        static_cast<ATTBaseGameLayer*>(static_cast<GJBaseGameLayer*>(this))->rebuildATTMap();
    }
};

// =========================================================
// 3. EJECUCIÓN DE LOS TRIGGERS AL ACTIVARSE (EffectGameObject)
// =========================================================
class $modify(EffectGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, GDVector<int> const* dynGroups) {
        auto attObj = static_cast<ATTGameObject*>(static_cast<GameObject*>(this))->m_fields.self();

        if (attObj->m_customTriggerType == 1 && layer) {
            static_cast<ATTBaseGameLayer*>(layer)->assignRealGroupToATT(
                attObj->m_targetAttGroup,
                attObj->m_assignGroupID
            );
            return;
        }

        if (attObj->m_customTriggerType == 2 && layer) {
            static_cast<ATTBaseGameLayer*>(layer)->switchGameplayMode(attObj->m_setPlatformer);
            return;
        }

        EffectGameObject::triggerObject(layer, uniqueID, dynGroups);
    }
};
// =========================================================
// 4. VENTANAS DE CONFIGURACIÓN PARA LOS TRIGGERS (Popups)
// =========================================================
class ATTTriggerConfigPopup : public geode::Popup {
protected:
    GameObject* m_targetObj = nullptr;

    bool init(GameObject* obj) {
        if (!Popup::init(280.f, 190.f)) return false;
        m_targetObj = obj;
        this->setTitle("Configurar ATT Trigger");

        auto f = static_cast<ATTGameObject*>(obj)->m_fields.self();
        auto size = m_mainLayer->getContentSize();

        auto lbl1 = CCLabelBMFont::create("ATT Group origen:", "goldFont.fnt");
        lbl1->setScale(0.5f);
        lbl1->setPosition({ size.width / 2.f - 45.f, size.height / 2.f + 22.f });
        m_mainLayer->addChild(lbl1);

        auto inp1 = TextInput::create(70.f, "1", "bigFont.fnt");
        inp1->setCommonFilter(CommonFilter::Uint);
        inp1->setMaxCharCount(4);
        inp1->setString(std::to_string(f->m_targetAttGroup));
        inp1->setPosition({ size.width / 2.f + 65.f, size.height / 2.f + 22.f });
        inp1->setCallback([f](std::string const& txt) {
            f->m_targetAttGroup = numFromString<int>(txt).unwrapOr(0);
        });
        m_mainLayer->addChild(inp1);

        auto lbl2 = CCLabelBMFont::create("Dar Group ID real:", "goldFont.fnt");
        lbl2->setScale(0.5f);
        lbl2->setPosition({ size.width / 2.f - 45.f, size.height / 2.f - 22.f });
        m_mainLayer->addChild(lbl2);

        auto inp2 = TextInput::create(70.f, "1", "bigFont.fnt");
        inp2->setCommonFilter(CommonFilter::Uint);
        inp2->setMaxCharCount(4);
        inp2->setString(std::to_string(f->m_assignGroupID));
        inp2->setPosition({ size.width / 2.f + 65.f, size.height / 2.f - 22.f });
        inp2->setCallback([f](std::string const& txt) {
            f->m_assignGroupID = numFromString<int>(txt).unwrapOr(0);
        });
        m_mainLayer->addChild(inp2);

        auto okSpr = ButtonSprite::create("Guardar", 60, true, "goldFont.fnt", "GJ_button_01.png", 30.f, 0.6f);
        auto okBtn = CCMenuItemSpriteExtra::create(okSpr, this, menu_selector(ATTTriggerConfigPopup::onClose));
        okBtn->setPosition({ size.width / 2.f, 28.f });
        m_buttonMenu->addChild(okBtn);

        return true;
    }

public:
    static ATTTriggerConfigPopup* create(GameObject* obj) {
        auto ret = new ATTTriggerConfigPopup();
        if (ret && ret->init(obj)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

class ModeTriggerConfigPopup : public geode::Popup {
protected:
    GameObject* m_targetObj = nullptr;
    CCLabelBMFont* m_stateLabel = nullptr;

    void updateLabel() {
        auto f = static_cast<ATTGameObject*>(m_targetObj)->m_fields.self();
        if (f->m_setPlatformer) {
            m_stateLabel->setString("Destino: MODO PLATAFORMA");
            m_stateLabel->setColor({ 100, 255, 140 });
        } else {
            m_stateLabel->setString("Destino: MODO CLASICO");
            m_stateLabel->setColor({ 120, 200, 255 });
        }
        applyCustomTriggerVisuals(m_targetObj, 2, f->m_setPlatformer);
    }

    void onToggleMode(CCObject*) {
        auto f = static_cast<ATTGameObject*>(m_targetObj)->m_fields.self();
        f->m_setPlatformer = !f->m_setPlatformer;
        this->updateLabel();
    }

    bool init(GameObject* obj) {
        if (!Popup::init(280.f, 170.f)) return false;
        m_targetObj = obj;
        this->setTitle("Trigger Cambio de Modo");

        auto size = m_mainLayer->getContentSize();

        m_stateLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_stateLabel->setScale(0.5f);
        m_stateLabel->setPosition({ size.width / 2.f, size.height / 2.f + 15.f });
        m_mainLayer->addChild(m_stateLabel);
        this->updateLabel();

        auto toggleSpr = ButtonSprite::create("Cambiar Modo", 110, true, "goldFont.fnt", "GJ_button_02.png", 30.f, 0.55f);
        auto toggleBtn = CCMenuItemSpriteExtra::create(toggleSpr, this, menu_selector(ModeTriggerConfigPopup::onToggleMode));
        toggleBtn->setPosition({ size.width / 2.f, size.height / 2.f - 28.f });
        m_buttonMenu->addChild(toggleBtn);

        return true;
    }

public:
    static ModeTriggerConfigPopup* create(GameObject* obj) {
        auto ret = new ModeTriggerConfigPopup();
        if (ret && ret->init(obj)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// =========================================================
// 5. CASILLA DE "ATT GROUP" EN EDIT GROUP (SetGroupIDLayer)
// =========================================================
class $modify(ATTSetGroupIDLayer, SetGroupIDLayer) {
    bool init(GameObject* obj, CCArray* objs) {
        if (!SetGroupIDLayer::init(obj, objs)) return false;

        int currentATT = 0;
        if (obj) {
            currentATT = static_cast<ATTGameObject*>(obj)->m_fields->m_attGroup;
        }

        auto winSize = CCDirector::get()->getWinSize();

        auto label = CCLabelBMFont::create("ATT Group:", "goldFont.fnt");
        label->setScale(0.55f);
        label->setPosition({ winSize.width / 2.f - 135.f, winSize.height / 2.f - 95.f });
        m_mainLayer->addChild(label);

        auto input = TextInput::create(70.f, "0", "bigFont.fnt");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(4);
        if (currentATT > 0) {
            input->setString(std::to_string(currentATT));
        }
        input->setCallback([obj, objs](std::string const& text) {
            int val = numFromString<int>(text).unwrapOr(0);
            if (obj) {
                static_cast<ATTGameObject*>(obj)->m_fields->m_attGroup = val;
            }
            if (objs) {
                for (auto item : CCArrayExt<GameObject*>(objs)) {
                    static_cast<ATTGameObject*>(item)->m_fields->m_attGroup = val;
                }
            }
        });
        input->setPosition({ winSize.width / 2.f - 60.f, winSize.height / 2.f - 95.f });
        m_mainLayer->addChild(input);

        return true;
    }
};
// =========================================================
// 6. BOTONES CON ICONO Y EDIT OBJECT EN EL EDITOR (EditorUI)
// =========================================================
class $modify(ATTEditorUI, EditorUI) {
    CCSprite* makeTriggerButtonIcon(char const* frameName, char const* tagText, ccColor3B tint) {
        auto bg = CCSprite::create("GJ_button_04.png");
        bg->setScale(0.72f);

        auto icon = CCSprite::createWithSpriteFrameName(frameName);
        if (!icon) icon = CCSprite::create("GJ_button_01.png");
        icon->setScale(0.65f);
        icon->setColor(tint);
        icon->setPosition({ bg->getContentSize().width / 2.f, bg->getContentSize().height / 2.f + 4.f });
        bg->addChild(icon);

        auto lbl = CCLabelBMFont::create(tagText, "bigFont.fnt");
        lbl->setScale(0.32f);
        lbl->setPosition({ bg->getContentSize().width / 2.f, 10.f });
        bg->addChild(lbl);

        return bg;
    }

    CCPoint getCenterGridPos() {
        auto winSize = CCDirector::get()->getWinSize();
        if (m_editorLayer && m_editorLayer->m_objectLayer) {
            auto worldCenter = m_editorLayer->m_objectLayer->convertToNodeSpace(
                ccp(winSize.width / 2.f, winSize.height / 2.f + 35.f)
            );
            float gx = std::round(worldCenter.x / 30.f) * 30.f + 15.f;
            float gy = std::round(worldCenter.y / 30.f) * 30.f + 15.f;
            return { gx, gy };
        }
        return { 150.f, 150.f };
    }

    void onCreateATTTrigger(CCObject*) {
        auto obj = this->createObject(1049, this->getCenterGridPos());
        if (obj) {
            auto f = static_cast<ATTGameObject*>(obj)->m_fields.self();
            f->m_customTriggerType = 1;
            f->m_targetAttGroup = 1;
            f->m_assignGroupID = 1;
            applyCustomTriggerVisuals(obj, 1, true);
            this->selectObject(obj, true);
        }
    }

    void onCreateModeTrigger(CCObject*) {
        auto obj = this->createObject(1049, this->getCenterGridPos());
        if (obj) {
            auto f = static_cast<ATTGameObject*>(obj)->m_fields.self();
            f->m_customTriggerType = 2;
            f->m_setPlatformer = true;
            applyCustomTriggerVisuals(obj, 2, true);
            this->selectObject(obj, true);
        }
    }

    void editObject(CCObject* sender) {
        if (m_selectedObject) {
            auto f = static_cast<ATTGameObject*>(m_selectedObject)->m_fields.self();
            if (f->m_customTriggerType == 1) {
                ATTTriggerConfigPopup::create(m_selectedObject)->show();
                return;
            }
            if (f->m_customTriggerType == 2) {
                ModeTriggerConfigPopup::create(m_selectedObject)->show();
                return;
            }
        }
        EditorUI::editObject(sender);
    }

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({ winSize.width / 2.f, winSize.height - 24.f });

        auto spr1 = this->makeTriggerButtonIcon("edit_eToggleBtn_001.png", "ATT", { 0, 255, 170 });
        auto btn1 = CCMenuItemSpriteExtra::create(spr1, this, menu_selector(ATTEditorUI::onCreateATTTrigger));
        btn1->setPosition({ -24.f, 0.f });

        auto spr2 = this->makeTriggerButtonIcon("GJ_playBtn2_001.png", "MODO", { 255, 110, 110 });
        auto btn2 = CCMenuItemSpriteExtra::create(spr2, this, menu_selector(ATTEditorUI::onCreateModeTrigger));
        btn2->setPosition({ 24.f, 0.f });

        menu->addChild(btn1);
        menu->addChild(btn2);
        this->addChild(menu, 100);

        return true;
    }
};

// =========================================================
// 7. BLOQUEO DE SUBIDA A SERVIDORES OFICIALES (ShareLevelLayer)
// =========================================================
bool levelUsesATTTriggers(GJGameLevel* level) {
    if (!level) return false;
    std::string raw = level->m_levelString;
    return (raw.find(",5001,") != std::string::npos || raw.find(",5002,") != std::string::npos);
}

class $modify(ATTShareLevelLayer, ShareLevelLayer) {
    void onShare(CCObject* sender) {
        if (levelUsesATTTriggers(m_level)) {
            FLAlertLayer::create(
                "Subida Oficial Bloqueada",
                "Este nivel contiene ATT Groups o ATTtriggers.\n\nPara evitar corromper los servidores oficiales de Geometry Dash, subelo unicamente al Servidor de ATTtriggers.",
                "Entendido"
            )->show();
            return;
        }
        ShareLevelLayer::onShare(sender);
    }
};
