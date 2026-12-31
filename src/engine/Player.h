// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#pragma once


/* -------------------------------------------------------------------------- */

#include "MapCell.h"

#include <cmath>
#include <math.h>
#include <map>
#include <vector>

class WorldMap;


/* -------------------------------------------------------------------------- */

class Player
{
private:
	int m_visualDeg;
	int m_xProjRes;
	int m_yProjRes;
	int m_slope;
	int m_maxSlope;
	int m_floorShadingPar;
	int m_deg90;
	int m_deg180;
	int m_deg270;
	int m_deg360;
	int m_degVisual;
	int m_degVisual2;
	double m_projCenter;

	std::vector<double> m_cosTbl;
	std::vector<double> m_sinTbl;
	std::vector<double> m_tanTbl;
	std::vector<double> m_invSinTbl;
	std::vector<double> m_invCosTbl;
	std::vector<double> m_invTanTbl;

	double m_x, m_y;
	int m_alpha;

	int normalizeDeg(int deg) const noexcept {
		deg %= m_deg360;

		if (deg < 0) {
			deg += m_deg360;
		}

		return deg;
	}

public:
	using Point2d = std::pair<double, double>;

	using Cell = ::Cell;

	Player(int x = 0,
		int y = 0,
		int visualDeg = 60,
		int xProjRes = 320,
		int yProjRes = 200,
		int slope = 0,
		double m_projCenter = double(0.5)) noexcept;

	int deg90() const noexcept {
		return m_deg90;
	}

	int deg180() const noexcept {
		return m_deg180;
	}

	int deg270() const noexcept {
		return m_deg270;
	}

	int deg360() const noexcept {
		return m_deg360;
	}

	int degHalfVisual() const noexcept {
		return m_degVisual2;
	}

	const double& tan(int ray) const noexcept {
		return m_tanTbl[ray];
	}

	const double& cos(int ray) const noexcept {
		return m_cosTbl[ray];
	}

	const double& sin(int ray) const noexcept {
		return m_sinTbl[ray];
	}

	const double& invsin(int ray) const noexcept {
		return m_invSinTbl[ray];
	}

	const double& invcos(int ray) const noexcept {
		return m_invCosTbl[ray];
	}

	const double& invtan(int ray) const noexcept {
		return m_invTanTbl[ray];
	}

	int getX() const noexcept {
		return int(m_x);
	}

	int getY() const noexcept {
		return int(m_y);
	}

	Point2d getPosition() const noexcept {
		return { m_x, m_y };
	}

	int getCol(int cellDx) const noexcept {
		return int(m_x / cellDx);
	}

	int getRow(int cellDy) const noexcept {
		return int(m_y / cellDy);
	}

	void setPos(const Point2d& position) noexcept {
		m_x = position.first;
		m_y = position.second;
	}

	Cell moveToH(int offset, WorldMap& wMap) {
		return moveTo(offset, wMap, -m_deg90);
	}

	Cell moveTo(int offset, WorldMap& wMap, int deg = 0);

	int getAlpha() const noexcept {
		return m_alpha;
	}

	void setAlpha(int alpha) noexcept {
		m_alpha = normalizeDeg(alpha);
	}

	void rotate(double rad) noexcept {
		setAlpha(int(m_alpha + rad));
	}

	// Looks toward a direction of the map, where 0 is east and 90 is south.
	void faceDegrees(double degrees) noexcept {
		const auto turn = std::fmod(degrees, 360.0);
		setAlpha(static_cast<int>(std::round((turn < 0.0 ? turn + 360.0 : turn)
			* static_cast<double>(m_deg360) / 360.0)) - m_degVisual2);
	}

	int getSlope() const noexcept {
		return m_slope;
	}

	void setSlope(int slope) noexcept {
		m_slope = slope > m_maxSlope ? m_maxSlope : slope < -m_maxSlope ? -m_maxSlope : slope;
	}

	void setSlopeLimit(int limit) noexcept {
		m_maxSlope = limit;
		setSlope(m_slope);
	}

	// For a renderer that only moves the picture up and down.
	int classicSlopeLimit() const noexcept {
		return m_yProjRes / 3;
	}

	// For a scene: beyond what the player can reach with the keys.
	void setSceneSlope(int slope) noexcept {
		m_slope = slope;
	}

	int getXProjRes() const noexcept {
		return m_xProjRes;
	}

	int getYProjRes() const noexcept {
		return m_yProjRes;
	}

	double getCenterProj() const noexcept {
		return m_projCenter;
	}

	void setCenterProj(double projCenter) noexcept {
		m_projCenter = projCenter;
	}
};


/* -------------------------------------------------------------------------- */
