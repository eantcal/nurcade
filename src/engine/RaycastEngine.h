// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2018
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#pragma once

#include "Color.h"
#include "ColumnDepthBuffer.h"
#include "FrameBuffer.h"
#include "MapCell.h"
#include "RayCaster.h"
#include "Sprite.h"
#include "WorldMap.h"
#include "Player.h"

#pragma warning (disable: 4786)
#include <math.h>
#include <algorithm>
#include <span>
#include <vector>


/* -------------------------------------------------------------------------- */

class ViewWeapon;
class WorldMap;


/* -------------------------------------------------------------------------- */

using Point2d = std::pair<double, double>;


/* -------------------------------------------------------------------------- */

class RaycastEngine
{
public:
    explicit RaycastEngine(double scale) : m_scale(scale)
    {
        m_ceilFloorShadingPar = m_scale / m_depthShadingPar;
    }

    ~RaycastEngine() = default;

    void setShadingBrighter() noexcept {
        m_depthShadingPar /= 1.1;

        if (m_depthShadingPar < 1.0) {
            m_depthShadingPar = 1.0;
        }

        m_ceilFloorShadingPar = m_scale / m_depthShadingPar;
    }

    void setShadingDarker() noexcept {
        m_depthShadingPar *= 1.1;
        m_ceilFloorShadingPar = m_scale / m_depthShadingPar;
    }

    double getDepthShadingLevel() const noexcept {
        return m_depthShadingPar;
    }

    void setDepthShadingLevel(double level) noexcept {
        m_depthShadingPar = level;
        
        if (m_depthShadingPar < 1.0) {
            m_depthShadingPar = 1.0;
        }

        m_ceilFloorShadingPar = m_scale / m_depthShadingPar;
    }

    double brightness() const noexcept {
        return m_brightness;
    }

    void setBrightness(double brightness) noexcept {
        m_brightness = std::clamp(brightness, 0.05, 2.0);
    }

    // Per-phase timing of the last renderToFrameBuffer call, in milliseconds.
    // Populated every frame; the cost is a handful of clock reads, so it is
    // always on and adds no per-pixel work. Used by the offscreen benchmark to
    // produce a baseline breakdown before/after optimizations.
    struct RenderProfile {
        double skyMs = 0.0;
        double wallsFloorCeilingMs = 0.0;
        double spritesMs = 0.0;
        double transparentWallsMs = 0.0;
        double viewWeaponMs = 0.0;
        double totalMs = 0.0;
    };

    void renderToFrameBuffer(
        const Player& camera,
        const WorldMap& aMap,
        std::span<const Sprite> sprites,
        uint32_t width,
        uint32_t height,
        const ViewWeapon* viewWeapon = nullptr);

    const RenderProfile& lastRenderProfile() const noexcept {
        return m_lastProfile;
    }

    const FrameBuffer& frameBuffer() const noexcept {
        return m_frameBuffer;
    }

    const ColumnDepthBuffer& columnDepthBuffer() const noexcept {
        return m_columnDepthBuffer;
    }

private:
    void drawPixel32(unsigned int x, unsigned int y, Color color_value) noexcept {
        m_frameBuffer.setPixel(x, y, color_value);
    }

    void drawAlphaPixel32(unsigned int x, unsigned int y, Color color_value) noexcept {
        const auto alpha = colorAlpha(color_value);
        if (alpha == 0) {
            return;
        }

        if (alpha == 255) {
            drawPixel32(x, y, color_value);
            return;
        }

        const auto dest = m_frameBuffer.pixel(x, y);
        const auto invAlpha = 255 - alpha;
        drawPixel32(
            x,
            y,
            makeColor(
                (colorRed(color_value) * alpha + colorRed(dest) * invAlpha) / 255,
                (colorGreen(color_value) * alpha + colorGreen(dest) * invAlpha) / 255,
                (colorBlue(color_value) * alpha + colorBlue(dest) * invAlpha) / 255));
    }

    void renderTranspWall(
        const Player& camera,
        const WorldMap& aMap,
        bool render_internal_wall);

    void renderSprites(
        const Player& camera,
        const WorldMap& map,
        std::span<const Sprite> sprites);
    void renderViewWeapon(const Player& camera, const ViewWeapon& weapon);

    static double rayToRadians(const Player& camera, int ray) noexcept;

    FrameBuffer m_frameBuffer;
    RenderProfile m_lastProfile;
    ColumnDepthBuffer m_columnDepthBuffer;
    std::vector<double> m_opaquePixelDepthBuffer;
    std::vector<double> m_spritePixelDepthBuffer;

    void vertint1st(
        const Player& camera,
        const WorldMap& map,
        int ray, 
        const double& M, 
        Point2d& point) const noexcept;

    void horzint1st(
        const Player& camera,
        const WorldMap& map,
        int ray, 
        const double& M1, 
        Point2d& point) const noexcept;

    void vertint(
        const Player& camera,
        const WorldMap& map,
        const Point2d& firstInt, 
        int ray, 
        const double& M, 
        Point2d& point) const noexcept;

    void horzint(
        const Player& camera,
        const WorldMap& map,
        const Point2d& firstInt, 
        int ray, 
        const double& M1, 
        Point2d& point) const noexcept;

    double horzDist(const Player& camera, const Point2d& h_inter, int ray) const noexcept {
        return (h_inter.second - camera.getY()) *camera.invsin(ray);
    }

    double vertDist(const Player& camera, const Point2d& v_inter, int ray) const noexcept {
        return (v_inter.first - camera.getX()) *camera.invcos(ray);
    }

    bool isInClientRect(const WorldMap& map, const Point2d& point) const noexcept {
        return point.first >= 0 && point.first <= map.getMaxX() &&
            point.second >= 0 && point.second <= map.getMaxY();
    }

    Cell horzWall(
        const Player& camera,
        const WorldMap& map,
        const Point2d& point,
        int ray) const noexcept;
    Cell vertWall(
        const Player& camera,
        const WorldMap& map,
        const Point2d& point,
        int ray) const noexcept;

    Cell horzIntWall(
        const Player& camera,
        const WorldMap& map,
        const Point2d& point,
        int ray) const noexcept;
    Cell vertIntWall(
        const Player& camera,
        const WorldMap& map,
        const Point2d& point,
        int ray) const noexcept;

    void shadingStretchBtl(
        int xDest, int yDest,
        int heightDest,
        int xSrc, int ySrc,
        int height_source, int widthSrc,
        int maxVisibleY, double depthPar, const Texture* texture,
        double wallDepth,
        const Texture* overlayTexture = nullptr
    );

    void transpShadingStretchBtl(
        int xDest, int yDest,
        int heightDest,
        int xSrc, int ySrc,
        int height_source, int widthSrc,
        int maxVisibleY, double depthPar, const Texture* texture,
        int transpC,
        double wallDepth,
        const Texture* overlayTexture = nullptr
    );

private:
    double m_scale = 0;
    double m_depthShadingPar = 100.0;
    double m_ceilFloorShadingPar = 0;
    double m_brightness = 1.0;

    int m_fps = 0;
};
