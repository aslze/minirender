#include "minirender/Renderer.h"
#include <asl/Matrix3.h>

#define PREMULT
#define FAST_LIGHT
#define POINTLIGHT
#define FCULL_MESH
// #define FCULL_TRIANGLE

using namespace asl;

namespace minirender
{

inline Vec3 htransform(const Matrix4& m, const Vec3& p)
{
	float iw = 1 / (m(3, 0) * p.x + m(3, 1) * p.y + m(3, 2) * p.z + m(3, 3));
	return Vec3((m(0, 0) * p.x + m(0, 1) * p.y + m(0, 2) * p.z + m(0, 3)) * iw,
	            (m(1, 0) * p.x + m(1, 1) * p.y + m(1, 2) * p.z + m(1, 3)) * iw,
	            (m(2, 0) * p.x + m(2, 1) * p.y + m(2, 2) * p.z + m(2, 3)) * iw);
}

inline Vec3 mix(float k[3], const Vec3 v[3])
{
	// float x[4][4] = {
	//	{ v[0].x, v[0].y, v[0].z, 0 }, { v[1].x, v[1].y, v[1].z, 0 }, { v[2].x, v[2].y, v[2].z, 0 }, { 0, 0, 0, 0 }
	// };
	float x[4][4] = {
		{ v[0].x, v[1].x, v[2].x, 0 }, { v[0].y, v[1].y, v[2].y, 0 }, { v[0].z, v[1].z, v[2].z, 0 }, { 0, 0, 0, 0 }
	};
	float y[4] = { 0, 0, 0, 0 };
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
			y[i] += k[j] * x[i][j];
	}

	return Vec3(y[0], y[1], y[2]);
}

Matrix4 projectionOrtho(float l, float r, float b, float t, float n, float f)
{
	return Matrix4(2 / (r - l), 0, 0, -(r + l) / (r - l), 0, 2 / (t - b), 0, -(t + b) / (t - b), 0, 0, -2 / (f - n),
	               -(f + n) / (f - n), 0, 0, 0, 1);
}

Matrix4 projectionPerspective(float l, float r, float b, float t, float n, float f)
{
	return Matrix4(2 * n / (r - l), 0, (r + l) / (r - l), 0, 0, 2 * n / (t - b), (t + b) / (t - b), 0, 0, 0,
	               -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0);
}

Matrix4 projectionCV(const Matrix4& K, float w, float h, float n, float f)
{
	return Matrix4(K(0, 0) * 2 / w, K(0, 1) * 2 / w, -2 * K(0, 2) / w + 1, 0, K(1, 0) * 2 / h, K(1, 1) * 2 / h,
	               2 * K(1, 2) / h - 1, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0);
}

Matrix4 projectionFrustum(float fov, float aspect, float n, float f)
{
	float t = tan(fov / 2);
	return projectionPerspective(-n * t * aspect, n * t * aspect, -n * t, n * t, n, f);
}

Matrix4 projectionFrustumH(float fov, float aspect, float n, float f)
{
	float t = tan(fov / 2);
	return projectionPerspective(-n * t, n * t, -n * t / aspect, n * t / aspect, n, f);
}

Matrix4 projectionOrtho(float fov, float aspect, float n, float f)
{
	return projectionOrtho(-fov * aspect / 2, fov * aspect / 2, -fov / 2, fov / 2, n, f);
}

Renderer::Renderer()
{
	setSize(800, 600);
	_projection = projectionOrtho(-40, 40, -30, 30, 50, 120);
	_light = Vec3(-0.15f, 0.6f, 1).normalized();
	_ambient = 0.1f;
	_defmaterial = new Material();
	_material = _defmaterial;
	_scene = nullptr;
	_lighting = true;
	_texturing = true;
	_bgcolor = Vec3(0, 0, 0);
	_lightIsPoint = false;
}

void Renderer::setSize(int w, int h)
{
	_image.resize(h, w);
	_depth.resize(h, w);
	_pnormals.resize(h, w);
	clear();
}

void Renderer::setScene(Shared<Scene> scene)
{
	_scene = scene;
}

void Renderer::clear()
{
	_image.set(_bgcolor);
	_depth.set(1e11f);
	if (_saveNormals)
		_pnormals.set(Vec3(0, 0, 1));
}

inline Vertex clip(float z, const Vertex& v1, const Vertex& v2)
{
	float k =
	    (fabs(v2.position.z - v1.position.z) < 1e-6f) ? 0.5f : (z - v1.position.z) / (v2.position.z - v1.position.z);
	Vertex v;
	v.position = k * v2.position + (1 - k) * v1.position;
	v.normal = k * v2.normal + (1 - k) * v1.normal;
	v.uv = k * v2.uv + (1 - k) * v1.uv;
	return v;
}

void Renderer::clipTriangle(float z, Vertex v[3])
{
	if (v[0].position.z > z && v[1].position.z > z && v[2].position.z > z)
		return;

	while (v[0].position.z < v[1].position.z || v[0].position.z < v[2].position.z)
	{
		swap(v[0], v[1]);
		swap(v[0], v[2]);
	}

	if (v[1].position.z > z)
	{
		Vertex v02 = clip(z, v[0], v[2]);
		Vertex v12 = clip(z, v[1], v[2]);
		paintTriangle(v02, v12, v[2], false);
	}
	else if (v[2].position.z > z)
	{
		Vertex v01 = clip(z, v[0], v[1]);
		Vertex v12 = clip(z, v[1], v[2]);
		paintTriangle(v01, v[1], v12, false);
	}
	else
	{
		Vertex v01 = clip(z, v[0], v[1]);
		Vertex v02 = clip(z, v[0], v[2]);
		paintTriangle(v01, v[1], v[2], false);
		paintTriangle(v01, v[2], v02, false);
	}
}

void Renderer::paintTriangle(const Vertex& v0, const Vertex& v1, const Vertex& v2, bool world)
{
	Vec3 vertices[3] = { v0.position, v1.position, v2.position };
	Vec3 normals[3] = { v0.normal, v1.normal, v2.normal };
	Vec2 texcoords[3] = { v0.uv, v1.uv, v2.uv };

	if (world && (vertices[0].z > _znear || vertices[1].z > _znear || vertices[2].z > _znear))
	{
		if (vertices[0].z > _znear && vertices[1].z > _znear && vertices[2].z > _znear)
			return;

		Vertex verts[3] = { v0, v1, v2 };
		clipTriangle(_znear, verts);
		return;
	}

	float w = (float)_image.cols(), h = (float)_image.rows();

	Vec3 ndc[3];
	Vec2 p[3];
	Vec2 pmin(1e30f, 1e30f);
	Vec2 pmax(-1e30f, -1e30f);

	for (int i = 0; i < 3; i++)
	{
		ndc[i] = htransform(_projection, vertices[i]);
	}

	for (int i = 0; i < 3; i++) // pixel coords
	{
		p[i].x = (1 + ndc[i].x) * (w / 2);
		p[i].y = (1 - ndc[i].y) * (h / 2);
		pmin = min(pmin, p[i]);
		pmax = max(pmax, p[i]);
	}

	if (pmax.x < 0 || pmax.y < 0 || pmin.x > w || pmin.y > h)
		return;

	float a = (p[0] - p[1]) ^ (p[2] - p[1]);

	if (a <= 0) // front face
	{
		return; // back face cull
	}

	// Sort indices, keeping the original attribute order and winding for shading.
	int order[3] = { 0, 1, 2 };
	if (p[order[0]].y > p[order[1]].y)
		swap(order[0], order[1]);
	if (p[order[1]].y > p[order[2]].y)
		swap(order[1], order[2]);
	if (p[order[0]].y > p[order[1]].y)
		swap(order[0], order[1]);
	int  top = order[0], middle = order[1], bottom = order[2];
	Vec3 weights[3] = { Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1) };
	// Barycentric weights are affine: their X gradient is constant over the triangle.
	Vec3 step = Vec3(p[1].y - p[2].y, p[2].y - p[0].y, p[0].y - p[1].y) * (-1.f / a);

	float zz[3] = { ndc[0].z, ndc[1].z, ndc[2].z };
	float iz[3] = { -1 / vertices[0].z, -1 / vertices[1].z, -1 / vertices[2].z };

	bool persp = _projection(3, 3) == 0;
	bool hasspecular = _material->shininess != 0;
	bool hastexture = _texturing && _material->texture.rows() > 0;

	Vec3        color = _material->diffuse;
	Vec3        emissive = _material->emissive;
	auto        mspecular = _material->specular;
	auto        shininess = _material->shininess;
	const auto& texture = _material->texture;

	// The middle vertex determines which side the long edge occupies in both halves.
	Vec2  longEdge = p[bottom] - p[top];
	bool  longIsLeft = (longEdge ^ (p[middle] - p[top])) < 0;
	float invLongDy = 1.f / longEdge.y;
	float longDx = longEdge.x * invLongDy;
	Vec3  longDweights = longIsLeft ? (weights[bottom] - weights[top]) * invLongDy : Vec3(0, 0, 0);

	// Each half uses the top-to-bottom edge and one of the two short edges.
	// Half-open spans exclude top/left pixel centers and include bottom/right.
	auto paintHalf = [&](int start, int end) {
		float dy = p[end].y - p[start].y;
		if (dy <= 0)
			return; // Flat tops/bottoms have no horizontal edge to walk.
		int firstRow = (int)(clamp(p[start].y + 0.5f, 0.f, h));
		int lastRow = (int)(clamp(p[end].y + 0.5f, 0.f, h));
		if (firstRow >= lastRow)
			return; // No visible pixel-center rows in this half.
		float invShortDy = 1.f / dy;
		float shortDx = (p[end].x - p[start].x) * invShortDy;
		int   l1 = longIsLeft ? top : start;
		int   r1 = longIsLeft ? start : top;
		float y = firstRow + 0.5f;
		float dxl = longIsLeft ? longDx : shortDx;
		float dxr = longIsLeft ? shortDx : longDx;
		Vec3  dweightsl = longIsLeft ? longDweights : (weights[end] - weights[start]) * invShortDy;
		float left = p[l1].x + (y - p[l1].y) * dxl;
		float right = p[r1].x + (y - p[r1].y) * dxr;
		Vec3  leftWeights = weights[l1] + (y - p[l1].y) * dweightsl;
		// Advance in the loop update so empty/clipped spans still step both edges.
		for (int i = firstRow; i < lastRow; ++i, left += dxl, right += dxr, leftWeights += dweightsl)
		{
			if (right <= left)
				continue;
			int firstCol = (int)(clamp(left + 0.5f, 0.f, w));
			int lastCol = (int)(clamp(right + 0.5f, 0.f, w));
			if (firstCol >= lastCol)
				continue;
			Vec3 pixelWeights = leftWeights + (firstCol + 0.5f - left) * step;
			for (int j = firstCol; j < lastCol; j++, pixelWeights += step)
			{
				float k[3] = { pixelWeights.x, pixelWeights.y, pixelWeights.z };

				float z;

				if (persp)
				{
					z = 1.f / (k[0] * iz[0] + k[1] * iz[1] + k[2] * iz[2]);
					k[0] *= iz[0] * z;
					k[1] *= iz[1] * z;
					k[2] *= iz[2] * z;
				}
				else
					z = k[0] * zz[0] + k[1] * zz[1] + k[2] * zz[2];

				auto& pixdepth = _depth(i, j);

				if (z < pixdepth)
				{
					pixdepth = z;

					if (hastexture)
					{
						Vec2 uv = k[0] * texcoords[0] + k[1] * texcoords[1] + k[2] * texcoords[2];
						color = texture(int(fract(uv.y) * texture.rows()), int(fract(uv.x) * texture.cols()));
					}

					Vec3 value = emissive;

					if (_lighting)
					{
						Vec3 position = k[0] * vertices[0] + k[1] * vertices[1] + k[2] * vertices[2];
						Vec3 lightdir = _lightIsPoint ? (_lightdir - position).normalized() : _lightdir;

#ifndef FAST_LIGHT
						Vec3 normal = (k[0] * normals[0] + k[1] * normals[1] + k[2] * normals[2]).normalized();
						value += (max(0.0f, normal * lightdir) + _ambient) * color;
#else
						Vec3 normal = (k[0] * normals[0] + k[1] * normals[1] + k[2] * normals[2]);
						value += (max(0.0f, normal * lightdir) / normal.length() + _ambient) * color;
#endif

						if (hasspecular)
						{
							Vec3 viewDir = position.normalized();
#ifndef FAST_LIGHT
							float specular =
							    pow(max((lightdir - viewDir).normalized() * normal, 0.0f), _material->shininess);
#else
							float specular = pow(max((lightdir - viewDir) * normal, 0.0f) /
							                         ((lightdir - viewDir).length() * normal.length()),
							                     shininess);
#endif
							value += specular * mspecular;
						}
						if (_saveNormals)
							_pnormals(i, j) = normal;
					}
					_image(i, j) = value;
				}
			}
		}
	};
	paintHalf(top, middle);
	paintHalf(middle, bottom);
}

void Renderer::render()
{
	clear();
	_renderables.clear();
	_scene->collectShapes(_renderables, Matrix4::identity());

	if (_lightIsPoint)
		_lightdir = _view * _light;
	else
		_lightdir = _light.normalized(); // this makes the light camera relative!

	_ambient = _scene->ambientLight;

	bool persp = _projection(3, 3) == 0;
	_znear = persp ? _projection(2, 3) / (_projection(2, 2) - 1) : (_projection(2, 3) + 1) / _projection(2, 2);
	_znear = -_znear;

	for (auto& item : _renderables)
	{
		paintMesh(item.mesh, item.transform);
	}
}

void Renderer::paintMesh(TriMesh* mesh, const Matrix4& transform)
{
	_material = (mesh->material) ? mesh->material : _defmaterial;
	_modelview = _view * transform;
	_normalmat = _modelview.inverse().t();

#ifdef FCULL_MESH
	auto bbox = mesh->getBbox(Matrix4::identity(), false, true); // should precompute this in the mesh and store it
	Vec3 corners[] = {
		_modelview * bbox.corners(0), _modelview * bbox.corners(1), _modelview * bbox.corners(2),
		_modelview * bbox.corners(3), _modelview * bbox.corners(4), _modelview * bbox.corners(5),
		_modelview * bbox.corners(6), _modelview * bbox.corners(7),
	};

	int o[6] = { 0 };
	for (int i = 0; i < 8; i++)
	{
		auto p = _projection * Vec4(corners[i], 1);
		if (p.x > p.w)
			o[0]++;
		if (p.x < -p.w)
			o[1]++;
		if (p.y > p.w)
			o[2]++;
		if (p.y < -p.w)
			o[3]++;
		if (p.z < -p.w)
			o[4]++;
		if (p.z > p.w)
			o[5]++;
	}

	if (o[0] == 8 || o[1] == 8 || o[2] == 8 || o[3] == 8 || o[4] == 8 || o[5] == 8)
		return;
#endif

#ifdef PREMULT
	_vertices.resize(mesh->vertices.length());
	_normals.resize(mesh->normals.length());

	for (int i = 0; i < _vertices.length(); i++)
		_vertices[i] = _modelview * mesh->vertices[i];

	for (int i = 0; i < _normals.length(); i++)
		_normals[i] = _normalmat * mesh->normals[i];
#endif

	for (int i = 0; i < mesh->indices.length(); i += 3)
	{
		int ia = mesh->indices[i];
		int ib = mesh->indices[i + 1];
		int ic = mesh->indices[i + 2];
#ifndef PREMULT
		Vec3 a = _modelview * mesh->vertices[ia];
		Vec3 b = _modelview * mesh->vertices[ib];
		Vec3 c = _modelview * mesh->vertices[ic];
		Vec3 na = _normalmat * mesh->normals[mesh->normalsI[i]];
		Vec3 nb = _normalmat * mesh->normals[mesh->normalsI[i + 1]];
		Vec3 nc = _normalmat * mesh->normals[mesh->normalsI[i + 2]];
#else
		Vec3& a = _vertices[ia];
		Vec3& b = _vertices[ib];
		Vec3& c = _vertices[ic];

#ifdef FCULL_TRIANGLE
		auto pa = _projection * Vec4(a, 1);
		auto pb = _projection * Vec4(b, 1);
		auto pc = _projection * Vec4(c, 1);

		if ((pa.x > pa.w && pb.x > pb.w && pc.x > pc.w) || (pa.x < -pa.w && pb.x < -pb.w && pc.x < -pc.w) ||
		    (pa.y > pa.w && pb.y > pb.w && pc.y > pc.w) || (pa.y < -pa.w && pb.y < -pb.w && pc.y < -pc.w))
			continue;
#endif

		Vec3& na = _normals[mesh->normalsI[i]];
		Vec3& nb = _normals[mesh->normalsI[i + 1]];
		Vec3& nc = _normals[mesh->normalsI[i + 2]];
#endif
		if (mesh->texcoords.length() > 0 && mesh->texcoordsI.length() > 0)
		{
			Vec2 ta = mesh->texcoords[mesh->texcoordsI[i]];
			Vec2 tb = mesh->texcoords[mesh->texcoordsI[i + 1]];
			Vec2 tc = mesh->texcoords[mesh->texcoordsI[i + 2]];
			paintTriangle(Vertex(a, na, ta), Vertex(b, nb, tb), Vertex(c, nc, tc));
		}
		else
			paintTriangle(Vertex(a, na), Vertex(b, nb), Vertex(c, nc));
	}
}

asl::Array2<asl::Vec3> Renderer::getImage() const
{
	return _image;
}

asl::Array2<asl::Vec3> Renderer::getRangeImage()
{
	bool  persp = _projection(3, 3) == 0;
	float zfar = persp ? _projection(2, 3) / (_projection(2, 2) + 1) : (_projection(2, 3) - 1) / _projection(2, 2);
	float fardepth = persp ? zfar : 1.0f;
	float neardepth = persp ? _znear : -1.0f;
	_points.resize(_depth.rows(), _depth.cols());
	float w = (float)_image.cols();
	float h = (float)_image.rows();

	for (int i = 0; i < _depth.rows(); i++)
		for (int j = 0; j < _depth.cols(); j++)
		{
			if (_depth(i, j) > fardepth)
				_points(i, j) = Vec3(0, 0, 0);
			else
			{
				float u = (j + 0.5f) / (w / 2) - 1;
				float v = -(i + 0.5f) / (h / 2) + 1;
				float z = -_depth(i, j);
				float x = -(u + _projection(0, 2)) * z / _projection(0, 0);
				float y = -(v + _projection(1, 2)) * z / _projection(1, 1);
				_points(i, j) = Vec3(x, y, z);
			}
		}

	return _points;
}

}
