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
// 4. CASILLA DE "ATT GROUP" EN EDIT GROUP (SetGroupIDLayer)
// =========================================================
class $modify(ATTSetGroupIDLayer, SetGroupIDLayer) {
    struct Fields {
        TextInput* m_attInput = nullptr;
    };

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

        m_fields->m_attInput = input;
        m_mainLayer->addChild(input);

        return true;
    }
};

// =========================================================
// 5. BOTONES EN EL EDITOR (EditorUI)
// =========================================================
class $modify(ATTEditorUI, EditorUI) {
    void onCreateATTTrigger(CCObject*) {
        auto obj = this->createObject(1049, { 0, 0 });
        if (obj) {
            auto f = static_cast<ATTGameObject*>(obj)->m_fields.self();
            f->m_customTriggerType = 1;
            f->m_targetAttGroup = 1;
            f->m_assignGroupID = 1;
            obj->setColor({ 0, 255, 170 });
            FLAlertLayer::create(
                "ATT Trigger Creado",
                "Trigger colocado en el origen.\nAsigna un <cg>ATT Group</c> en Edit Group a tus objetos.",
                "OK"
            )->show();
        }
    }

    void onCreateModeTrigger(CCObject*) {
        auto obj = this->createObject(1049, { 0, 0 });
        if (obj) {
            auto f = static_cast<ATTGameObject*>(obj)->m_fields.self();
            f->m_customTriggerType = 2;
            f->m_setPlatformer = true;
            obj->setColor({ 255, 90, 90 });
            FLAlertLayer::create(
                "Trigger de Modo Creado",
                "Trigger colocado en el origen.\nCambia entre <cy>Modo Clasico</c> y <cg>Modo Plataforma</c>.",
                "OK"
            )->show();
        }
    }

    void setupCreateMenu() {
        EditorUI::setupCreateMenu();

        auto menu = CCMenu::create();
        menu->setPosition({ 45.f, CCDirector::get()->getWinSize().height - 95.f });

        auto spr1 = ButtonSprite::create("ATT", 35, true, "bigFont.fnt", "GJ_button_01.png", 25.f, 0.5f);
        auto btn1 = CCMenuItemSpriteExtra::create(spr1, this, menu_selector(ATTEditorUI::onCreateATTTrigger));
        btn1->setPosition({ 0.f, 0.f });

        auto spr2 = ButtonSprite::create("MODO", 35, true, "bigFont.fnt", "GJ_button_06.png", 25.f, 0.45f);
        auto btn2 = CCMenuItemSpriteExtra::create(spr2, this, menu_selector(ATTEditorUI::onCreateModeTrigger));
        btn2->setPosition({ 45.f, 0.f });

        menu->addChild(btn1);
        menu->addChild(btn2);
        this->addChild(menu);
    }
};

// =========================================================
// 6. BLOQUEO DE SUBIDA A SERVIDORES OFICIALES (ShareLevelLayer)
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
