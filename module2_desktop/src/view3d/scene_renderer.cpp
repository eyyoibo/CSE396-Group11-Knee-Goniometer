/**
 * @file scene_renderer.cpp
 * @brief Implementation of scene_renderer.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "view3d/scene_renderer.hpp"

#include <QMatrix4x4>
#include <QOpenGLContext>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <map>
#include <vector>

#include "view3d/scene_shaders.hpp"

#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_TEXTURE_COMPARE_MODE
#define GL_TEXTURE_COMPARE_MODE 0x884C
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#endif
#ifndef GL_COMPARE_REF_TO_TEXTURE
#define GL_COMPARE_REF_TO_TEXTURE 0x884E
#endif

using namespace kg_view3d;

const QColor SceneRenderer::kBackground(0x16, 0x1B, 0x20);
const QColor SceneRenderer::kCameraColor(0xE0, 0x50, 0x8C);

namespace {

constexpr int kCapsules = 8;
constexpr int kShadowSize = 1024;
constexpr float kShadowReach = 1.6f;    // half the side of the lit square, metres
constexpr float kFarLegBrightness = 0.42f;
constexpr float kFarArmBrightness = 0.50f;
constexpr int kStoolSegments = 64;
constexpr float kFullTurn = 6.28318531f;
constexpr int kCushion = 0; // materials and "joints" of the stool
constexpr int kMetal = 1;
constexpr float kStoolHeight = 0.45f; // of the mesh; the seat is then moved to its height

double mixed(double a, double b, double part)
{
    return a + (b - a) * part;
}

float linear(float srgb)
{
    return srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
}

QVector3D rgb(const QColor &color)
{
    return QVector3D(color.redF(), color.greenF(), color.blueF());
}

QVector3D toQt(const kg_vec3_t &v)
{
    return QVector3D(float(v.x), float(v.y), float(v.z));
}

bool isLowerLeg(int joint, int side)
{
    return joint == KG_JOINT_SHANK_L + side || joint == KG_JOINT_FOOT_L + side
           || joint == KG_JOINT_TOE_L + side;
}

QByteArray source(std::initializer_list<const char *> parts)
{
    QByteArray text;
    for (const char *part : parts) {
        text += part;
    }
    text.replace("JOINTS", QByteArray::number(KG_JOINT_COUNT));
    text.replace("TENSIONS", QByteArray::number(2 * KG_MUSCLE_COUNT));
    text.replace("SWELL", QByteArray::number(KG_MODEL_SWELL, 'f', 4));
    text.replace("FIRST_ARM", QByteArray::number(KG_JOINT_UPPER_ARM_L));
    text.replace("GIRDLE_SHAPE", QByteArray::number(KG_SHAPE_GIRDLE));
    text.replace("GIRDLE_IN", QByteArray::number(KG_GIRDLE_IN, 'f', 4));
    text.replace("CAP_IN", QByteArray::number(KG_CAP_IN, 'f', 4));
    text.replace("CAP_LOW", QByteArray::number(KG_CAP_LOW, 'f', 4));
    text.replace("CAP_HIGH", QByteArray::number(KG_CAP_HIGH, 'f', 4));
    text.replace("MATERIALS", QByteArray::number(KG_MODEL_MAX_MATERIALS));
    text.replace("CAPSULES", QByteArray::number(kCapsules));
    return text;
}

} // namespace

/* -------------------------------------------------------- setting up and freeing */

QString SceneRenderer::build(QOpenGLShaderProgram &program, const QByteArray &vertex,
                             const QByteArray &fragment)
{
    const QByteArray version = es_ ? "#version 300 es\nprecision highp float;\n"
                                     "precision highp int;\n"
                                   : "#version 330 core\n";
    const bool fine = program.addShaderFromSourceCode(QOpenGLShader::Vertex, version + vertex)
                      && program.addShaderFromSourceCode(QOpenGLShader::Fragment,
                                                         version + fragment)
                      && program.link();
    return fine ? QString()
                : QStringLiteral("The graphics driver refused a shader: %1")
                      .arg(program.log().simplified().left(300));
}

/** Takes the programs of another widget if the contexts are shared, or compiles them. */
QString SceneRenderer::loadPrograms()
{
    // Only used in the thread of the windows. An entry of a group that is gone has expired.
    static std::map<QOpenGLContextGroup *, std::weak_ptr<Programs>> known;

    for (auto entry = known.begin(); entry != known.end();) {
        entry = entry->second.expired() ? known.erase(entry) : std::next(entry);
    }
    std::weak_ptr<Programs> &place = known[QOpenGLContextGroup::currentContextGroup()];
    programs_ = place.lock();
    if (programs_) {
        return QString();
    }

    programs_ = std::make_shared<Programs>();
    const struct {
        QOpenGLShaderProgram &program;
        QByteArray vertex;
        QByteArray fragment;
    } sources[] = {
        {programs_->shadow, source({kSkinning, kShadowVertex}), source({kShadowFragment})},
        {programs_->body, source({kSkinning, kBodyVertex}),
         source({kStudio, kShadowLookup, kBodyFragment})},
        {programs_->ghost, source({kSkinning, kBodyVertex}), source({kGhostFragment})},
        {programs_->wall, source({kWallVertex}), source({kStudio, kWallFragment})},
        {programs_->floor, source({kFloorVertex}),
         source({kStudio, kShadowLookup, kFloorFragment})},
        {programs_->picture, source({kWallVertex}), source({kPictureFragment})},
    };
    for (const auto &entry : sources) {
        const QString error = build(entry.program, entry.vertex, entry.fragment);
        if (!error.isEmpty()) {
            return error;
        }
    }
    place = programs_;
    return QString();
}

QString SceneRenderer::initialize(const kg_character_model_t &model)
{
    release();
    initializeOpenGLFunctions();
    es_ = QOpenGLContext::currentContext()->isOpenGLES();

    QString error = loadPrograms();
    if (!error.isEmpty()) {
        release();
        return error;
    }

    for (int i = 0; i < model.material_count; i++) {
        const kg_model_material_t &m = model.material[i];
        materials_[i] = QVector4D(linear(m.color[0]), linear(m.color[1]), linear(m.color[2]),
                                  m.roughness);
    }

    // The whole body first, then once more the triangles of each lower leg.
    std::vector<uint32_t> indices(model.index, model.index + model.index_count);
    for (int side = 0; side < 2; side++) {
        legFirst_[side] = int(indices.size());
        for (int i = 0; i < model.index_count; i += 3) {
            bool belongs = false;
            for (int k = 0; k < 3; k++) {
                const kg_model_vertex_t &vertex = model.vertex[model.index[i + k]];
                for (int w = 0; w < 4; w++) {
                    belongs = belongs
                              || (vertex.weight[w] > 0 && isLowerLeg(vertex.joint[w], side));
                }
            }
            if (belongs) {
                indices.insert(indices.end(), model.index + i, model.index + i + 3);
            }
        }
        legCount_[side] = int(indices.size()) - legFirst_[side];
    }
    body_ = std::make_unique<Mesh>();
    upload(*body_, model.vertex, model.vertex_count, indices.data(), int(indices.size()));
    body_->count = model.index_count;
    uploadStool();
    empty_ = std::make_unique<QOpenGLVertexArrayObject>();
    empty_->create();

    error = createShadowMap();
    if (error.isEmpty() && glGetError() != GL_NO_ERROR) {
        error = QStringLiteral("The graphics driver could not take the 3D character.");
    }
    if (!error.isEmpty()) {
        release();
        return error;
    }
    restoreState();
    ready_ = true;
    return QString();
}

void SceneRenderer::release()
{
    if (shadowTarget_ != 0) {
        glDeleteFramebuffers(1, &shadowTarget_);
    }
    if (shadowTexture_ != 0) {
        glDeleteTextures(1, &shadowTexture_);
    }
    if (imageTexture_ != 0) {
        glDeleteTextures(1, &imageTexture_);
    }
    shadowTarget_ = 0;
    shadowTexture_ = 0;
    imageTexture_ = 0;
    imageSize_ = QSize();
    releasePictures();
    body_.reset();
    stool_.reset();
    empty_.reset();
    programs_.reset();
    ready_ = false;
}

void SceneRenderer::releasePictures()
{
    smoothPicture_.reset();
    flatPicture_.reset();
}

void SceneRenderer::upload(Mesh &mesh, const kg_model_vertex_t *vertices, int vertexCount,
                           const uint32_t *indices, int indexCount)
{
    const auto at = [](size_t offset) { return reinterpret_cast<const void *>(offset); };
    const GLsizei stride = sizeof(kg_model_vertex_t);

    mesh.array.create();
    mesh.array.bind();
    mesh.vertices.create();
    mesh.vertices.bind();
    mesh.vertices.allocate(vertices, vertexCount * int(sizeof(kg_model_vertex_t)));
    mesh.indices.create();
    mesh.indices.bind();
    mesh.indices.allocate(indices, indexCount * int(sizeof(uint32_t)));
    mesh.count = indexCount;
    for (GLuint i = 0; i < 5; i++) {
        glEnableVertexAttribArray(i);
    }
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                          at(offsetof(kg_model_vertex_t, position)));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                          at(offsetof(kg_model_vertex_t, normal)));
    glVertexAttribIPointer(2, 4, GL_UNSIGNED_BYTE, stride, at(offsetof(kg_model_vertex_t, joint)));
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride,
                          at(offsetof(kg_model_vertex_t, weight)));
    glVertexAttribIPointer(4, 4, GL_UNSIGNED_BYTE, stride,
                           at(offsetof(kg_model_vertex_t, material)));
    mesh.array.release();
    mesh.vertices.release();
    mesh.indices.release();
}

/** A round stool: its outline is turned about the y axis. */
void SceneRenderer::uploadStool()
{
    struct Point {
        float radius, y;
        int part;       // what it moves with: the seat or the foot
        int material;
        bool sharp;     // the next piece starts with an edge here
    };
    const float r = float(KG_STOOL_RADIUS);
    const float h = kStoolHeight;
    const Point outline[] = {
        {0.000f, h, 0, kCushion, false},          {r - 0.040f, h, 0, kCushion, false},
        {r - 0.018f, h - 0.004f, 0, kCushion, false}, {r - 0.005f, h - 0.014f, 0, kCushion, false},
        {r, h - 0.030f, 0, kCushion, false},      {r - 0.002f, h - 0.046f, 0, kCushion, false},
        {r - 0.012f, h - 0.058f, 0, kCushion, true}, {r - 0.020f, h - 0.058f, 0, kMetal, false},
        {r - 0.020f, h - 0.068f, 0, kMetal, true}, {0.030f, h - 0.072f, 0, kMetal, true},
        {0.028f, h - 0.105f, 0, kMetal, true},    {0.020f, h - 0.105f, 0, kMetal, true},
        {0.020f, 0.060f, 1, kMetal, false},       {0.024f, 0.038f, 1, kMetal, false},
        {0.045f, 0.027f, 1, kMetal, false},       {r - 0.010f, 0.014f, 1, kMetal, false},
        {r, 0.008f, 1, kMetal, false},            {r, 0.000f, 1, kMetal, false},
    };
    const int points = int(std::size(outline));
    std::vector<kg_model_vertex_t> vertices;
    std::vector<uint32_t> indices;

    for (int i = 0; i + 1 < points; i++) {
        // Smooth normals inside a piece, an edge where a new one starts.
        const auto across = [&](int k) {
            const QVector2D along(outline[k + 1].radius - outline[k].radius,
                                  outline[k + 1].y - outline[k].y);
            return QVector2D(-along.y(), along.x()).normalized();
        };
        const QVector2D here = across(i);
        const bool joinedBefore = i > 0 && !outline[i].sharp
                                  && outline[i - 1].material == outline[i].material;
        const bool joinedAfter = i + 2 < points && !outline[i + 1].sharp
                                 && outline[i + 1].material == outline[i].material;
        const QVector2D normal[2] = {
            joinedBefore ? (here + across(i - 1)).normalized() : here,
            joinedAfter ? (here + across(i + 1)).normalized() : here,
        };
        const uint32_t first = uint32_t(vertices.size());

        for (int s = 0; s <= kStoolSegments; s++) {
            const float a = kFullTurn * float(s) / kStoolSegments;
            for (int k = 0; k < 2; k++) {
                const Point &p = outline[i + k];
                kg_model_vertex_t v{};
                v.position[0] = p.radius * std::cos(a);
                v.position[1] = p.y;
                v.position[2] = p.radius * std::sin(a);
                v.normal[0] = normal[k].x() * std::cos(a);
                v.normal[1] = normal[k].y();
                v.normal[2] = normal[k].x() * std::sin(a);
                v.joint[0] = uint8_t(p.part);
                v.weight[0] = 255;
                v.material = uint8_t(outline[i].material);
                v.occlusion = p.part == 0 && p.y < h - 0.05f ? 120 : 235;
                vertices.push_back(v);
            }
            if (s < kStoolSegments) {
                const uint32_t q = first + 2 * uint32_t(s);
                indices.insert(indices.end(), {q, q + 2, q + 1, q + 1, q + 2, q + 3});
            }
        }
    }
    stool_ = std::make_unique<Mesh>();
    upload(*stool_, vertices.data(), int(vertices.size()), indices.data(), int(indices.size()));
}

QString SceneRenderer::createShadowMap()
{
    const GLuint before = QOpenGLContext::currentContext()->defaultFramebufferObject();

    glGenTextures(1, &shadowTexture_);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);

    const GLenum none = GL_NONE;
    glGenFramebuffers(1, &shadowTarget_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowTarget_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTexture_, 0);
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, before);
    return complete ? QString()
                    : QStringLiteral("The graphics driver does not support shadow maps.");
}

/* ------------------------------------------------------------------ one picture */

void SceneRenderer::drawMesh(Mesh &mesh, int first, int count)
{
    mesh.array.bind();
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT,
                   reinterpret_cast<const void *>(size_t(first) * sizeof(uint32_t)));
    mesh.array.release();
}

namespace {

void setSkin(QOpenGLShaderProgram &program, const kg_rig_t *rig, const kg_rig_pose_t *pose)
{
    float skin[KG_JOINT_COUNT][4];

    kg_rig_skin(rig, pose, skin);
    program.setUniformValueArray("u_skin", &skin[0][0], KG_JOINT_COUNT, 4);
    program.setUniformValueArray("u_tension", &pose->tension[0][0], 2 * KG_MUSCLE_COUNT, 1);
}

/** The stool stands on the floor and its seat is moved to the height of the person. */
void setStoolSkin(QOpenGLShaderProgram &program, const kg_rig_pose_t *pose)
{
    float skin[KG_JOINT_COUNT][4] = {};

    for (auto &joint : skin) {
        joint[0] = 1.0f;
    }
    skin[0][2] = float(pose->stool_height) - kStoolHeight;
    program.setUniformValueArray("u_skin", &skin[0][0], KG_JOINT_COUNT, 4);
}

void setMatrix(QOpenGLShaderProgram &program, const char *name, const float *columns)
{
    program.setUniformValue(name, QMatrix4x4(columns).transposed()); // it wants rows
}

} // namespace

void SceneRenderer::drawShadowMap(const SceneView &view)
{
    // Looking along the key light at the middle of the scene.
    const QVector3D middle(0.0f, 0.85f, float(0.25 * view.stool));
    QMatrix4x4 matrix;
    matrix.ortho(-kShadowReach, kShadowReach, -kShadowReach, kShadowReach, 0.5f, 7.5f);
    matrix.lookAt(middle + 4.0f * key_, middle, QVector3D(0.0f, 1.0f, 0.0f));
    std::memcpy(shadowView_, matrix.constData(), sizeof(shadowView_));

    glBindFramebuffer(GL_FRAMEBUFFER, shadowTarget_);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    programs_->shadow.bind();
    setMatrix(programs_->shadow, "u_view", shadowView_);
    setSkin(programs_->shadow, view.rig, view.pose);
    drawMesh(*body_, 0, body_->count);
    if (view.stool > 0.5) {
        setStoolSkin(programs_->shadow, view.pose);
        drawMesh(*stool_, 0, stool_->count);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}

/** The uniforms of the studio, in every program that shows the wall or the key light. */
void SceneRenderer::setStudio(QOpenGLShaderProgram &program, const SceneView &view, QSize size)
{
    const kg_picture_point_t middle = kg_side_camera_project(
        &view.camera, kg_vec3(0.0, 0.95, view.pose->joint[KG_JOINT_PELVIS].z));
    const float ratio = float(size.height() / view.camera.height);
    const float metre = float(middle.scale) * ratio;

    program.setUniformValue("u_size", QVector2D(float(size.width()), float(size.height())));
    program.setUniformValue("u_background", rgb(kBackground));
    // Behind the person, but near the middle also when zoomed in, and never cut off.
    const float w = float(size.width());
    const float h = float(size.height());
    const QVector4D glow(std::clamp(float(middle.x) * ratio, 0.4f * w, 0.6f * w),
                         std::clamp(h - float(middle.y) * ratio, 0.4f * h, 0.6f * h),
                         std::min(1.2f * metre, 0.52f * w), std::min(1.35f * metre, 0.60f * h));
    program.setUniformValue("u_glow", glow);
    program.setUniformValue("u_key_direction", key_);
    setMatrix(program, "u_shadow_view", shadowView_);
    program.setUniformValue("u_shadow_map", 0);
    float matrix[16];
    kg_side_camera_matrix(&view.camera, matrix);
    setMatrix(program, "u_view", matrix);
}

void SceneRenderer::drawFloor(const SceneView &view, QSize size)
{
    const kg_rig_pose_t &pose = *view.pose;
    QVector4D from[kCapsules];
    QVector3D to[kCapsules];
    GLfloat strength[kCapsules];
    int n = 0;
    const auto add = [&](const QVector3D &a, const QVector3D &b, float radius, float amount) {
        from[n] = QVector4D(a, radius);
        to[n] = b;
        strength[n] = amount;
        n++;
    };
    const auto at = [&](int joint) { return toQt(pose.joint[joint]); };

    for (int side = 0; side < 2; side++) {
        // The foot: from the heel to the toes, just above the sole.
        const float c = float(std::cos(pose.turn[KG_JOINT_FOOT_L + side]));
        const float s = float(std::sin(pose.turn[KG_JOINT_FOOT_L + side]));
        const QVector3D ankle = at(KG_JOINT_FOOT_L + side);
        const float down = 0.045f - float(view.rig->bind[KG_JOINT_FOOT_L + side].y);
        const auto sole = [&](float z) {
            return ankle + QVector3D(0.0f, c * down - s * z, s * down + c * z);
        };
        add(sole(-0.03f), sole(0.15f), 0.046f, 1.0f);
        add(at(KG_JOINT_FOOT_L + side), at(KG_JOINT_SHANK_L + side), 0.055f, 0.8f);
        add(at(KG_JOINT_SHANK_L + side), at(KG_JOINT_THIGH_L + side), 0.08f, 0.8f);
    }
    add(at(KG_JOINT_PELVIS), at(KG_JOINT_CHEST), 0.15f, 0.8f);
    add(QVector3D(0.0f, 0.02f, -0.1f), QVector3D(0.0f, 0.02f, 0.1f), 0.1f, float(view.stool));
    static_assert(kCapsules == 8, "two legs of three capsules, the trunk and the stool");

    programs_->floor.bind();
    setStudio(programs_->floor, view, size);
    const kg_side_camera_t &camera = view.camera;
    const float middle = float(0.05 + 0.2 * view.stool);
    const double metre = kg_side_camera_project(&camera, kg_vec3(0.0, 0.0, middle)).scale;
    programs_->floor.setUniformValue("u_middle", middle);
    // The light ends at the edges of the picture, which lie along z or, from the front, x.
    const double half = 0.5 * camera.width / metre;
    programs_->floor.setUniformValue(
        "u_reach", QVector2D(float(mixed(1.55, std::min(1.55, half), view.turn)),
                             float(mixed(std::min(1.45, half), 1.45, view.turn))));
    programs_->floor.setUniformValueArray("u_from", from, kCapsules);
    programs_->floor.setUniformValueArray("u_to", to, kCapsules);
    programs_->floor.setUniformValueArray("u_strength", strength, kCapsules, 1);
    empty_->bind();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    empty_->release();
}

void SceneRenderer::drawBody(const SceneView &view, QSize size)
{
    GLfloat brightness[KG_JOINT_COUNT];
    const int farSide = view.nearSide == KG_LEFT ? KG_RIGHT : KG_LEFT;

    // From the front no side is the far one.
    const float turn = float(view.turn);
    const float leg = kFarLegBrightness + (1.0f - kFarLegBrightness) * turn;
    const float arm = kFarArmBrightness + (1.0f - kFarArmBrightness) * turn;
    std::fill(std::begin(brightness), std::end(brightness), 1.0f);
    brightness[KG_JOINT_THIGH_L + farSide] = leg;
    brightness[KG_JOINT_SHANK_L + farSide] = leg;
    brightness[KG_JOINT_FOOT_L + farSide] = leg;
    brightness[KG_JOINT_TOE_L + farSide] = leg;
    brightness[KG_JOINT_UPPER_ARM_L + farSide] = arm;
    brightness[KG_JOINT_FOREARM_L + farSide] = arm;
    brightness[KG_JOINT_HAND_L + farSide] = arm;

    programs_->body.bind();
    setStudio(programs_->body, view, size);
    setSkin(programs_->body, view.rig, view.pose);
    programs_->body.setUniformValue("u_eye", toQt(view.camera.eye));
    programs_->body.setUniformValue("u_fill_direction", fill_);
    programs_->body.setUniformValue("u_rim_direction", rim_);
    programs_->body.setUniformValue("u_alpha", 1.0f);
    programs_->body.setUniformValueArray("u_joint_value", brightness, KG_JOINT_COUNT, 1);
    programs_->body.setUniformValueArray("u_material", materials_, KG_MODEL_MAX_MATERIALS);
    drawMesh(*body_, 0, body_->count);
}

/** Directly after drawBody(): uses the light that is set there. */
void SceneRenderer::drawStool(const SceneView &view)
{
    QVector4D materials[KG_MODEL_MAX_MATERIALS];
    GLfloat brightness[KG_JOINT_COUNT];

    materials[kCushion] = QVector4D(0.030f, 0.040f, 0.050f, 0.55f);
    materials[kMetal] = QVector4D(0.17f, 0.18f, 0.20f, 0.36f);
    std::fill(std::begin(brightness), std::end(brightness), 1.0f);
    setStoolSkin(programs_->body, view.pose);
    programs_->body.setUniformValueArray("u_material", materials, KG_MODEL_MAX_MATERIALS);
    programs_->body.setUniformValueArray("u_joint_value", brightness, KG_JOINT_COUNT, 1);
    programs_->body.setUniformValue("u_alpha", float(view.stool));
    if (view.stool < 1.0) {
        glEnable(GL_BLEND);
    }
    drawMesh(*stool_, 0, stool_->count);
    glDisable(GL_BLEND);
}

void SceneRenderer::drawCameraLegs(const SceneView &view)
{
    GLfloat belongs[KG_JOINT_COUNT] = {};
    const auto drawLegs = [&] {
        for (int side = 0; side < 2; side++) {
            if (view.cameraLeg[side]) {
                drawMesh(*body_, legFirst_[side], legCount_[side]);
            }
        }
    };

    for (int side = 0; side < 2; side++) {
        const float value = view.cameraLeg[side] ? 1.0f : 0.0f;
        belongs[KG_JOINT_SHANK_L + side] = value;
        belongs[KG_JOINT_FOOT_L + side] = value;
        belongs[KG_JOINT_TOE_L + side] = value;
    }
    programs_->ghost.bind();
    float matrix[16];
    kg_side_camera_matrix(&view.camera, matrix);
    setMatrix(programs_->ghost, "u_view", matrix);
    setSkin(programs_->ghost, view.rig, view.cameraPose);
    programs_->ghost.setUniformValue("u_eye", toQt(view.camera.eye));
    programs_->ghost.setUniformValue("u_color", rgb(kCameraColor));
    programs_->ghost.setUniformValueArray("u_joint_value", belongs, KG_JOINT_COUNT, 1);

    // In front of everything: first only its depth, then only its nearest surface.
    glClear(GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    drawLegs();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    drawLegs();
    glDisable(GL_BLEND);
}

void SceneRenderer::draw(const SceneView &view, GLuint target, QSize size)
{
    if (!ready_) {
        return;
    }
    // The light turns with the camera, so both sides of the person look the same.
    const float from = view.nearSide == KG_LEFT ? 1.0f : -1.0f;
    key_ = QVector3D(0.42f * from, 0.62f, 0.66f).normalized();
    // It brightens what the key light leaves dark, so it moves to its other side.
    const float turn = float(view.turn);
    fill_ = QVector3D(from * (0.75f - 1.65f * turn), 0.12f, -0.65f + 0.95f * turn).normalized();
    rim_ = QVector3D(-0.62f * from, 0.62f, -0.48f).normalized();

    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearDepthf(1.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    drawShadowMap(view);

    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, size.width(), size.height());
    glClearColor(float(kBackground.redF()), float(kBackground.greenF()),
                 float(kBackground.blueF()), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    programs_->wall.bind();
    setStudio(programs_->wall, view, size);
    empty_->bind();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    empty_->release();
    drawFloor(view, size); // everything else is above it
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);

    drawBody(view, size);
    if (view.stool > 0.0) {
        drawStool(view);
    }
    if (view.cameraPose != nullptr) {
        drawCameraLegs(view);
    }
    restoreState();
}

void SceneRenderer::drawOver(const SceneView &view, GLuint target, QSize size, float opacity)
{
    if (!ready_) {
        return;
    }
    if (!flatPicture_ || flatPicture_->size() != size) {
        QOpenGLFramebufferObjectFormat smooth;
        smooth.setSamples(4);
        smooth.setAttachment(QOpenGLFramebufferObject::Depth);
        smoothPicture_ = std::make_unique<QOpenGLFramebufferObject>(size, smooth);
        flatPicture_ = std::make_unique<QOpenGLFramebufferObject>(size);
    }
    if (!smoothPicture_->isValid() || !flatPicture_->isValid()) {
        return; // no memory for the soft change: it is a sudden one then
    }
    draw(view, smoothPicture_->handle(), size);
    QOpenGLFramebufferObject::blitFramebuffer(flatPicture_.get(), smoothPicture_.get());

    layOver(flatPicture_->texture(), target, size, opacity, false);
}

void SceneRenderer::drawImage(const QImage &image, GLuint target)
{
    if (!ready_ || image.format() != QImage::Format_ARGB32_Premultiplied) {
        return;
    }
    const bool newSize = image.size() != imageSize_;
    if (imageTexture_ == 0) {
        glGenTextures(1, &imageTexture_);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, imageTexture_);
    if (newSize) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, image.constBits());
        imageSize_ = image.size();
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width(), image.height(), GL_RGBA,
                        GL_UNSIGNED_BYTE, image.constBits());
    }
    layOver(imageTexture_, target, image.size(), 1.0f, true);
}

void SceneRenderer::layOver(GLuint texture, GLuint target, QSize size, float opacity, bool image)
{
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, size.width(), size.height());
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    programs_->picture.bind();
    programs_->picture.setUniformValue("u_picture", 0);
    programs_->picture.setUniformValue("u_size", QVector2D(size.width(), size.height()));
    programs_->picture.setUniformValue("u_alpha", opacity);
    programs_->picture.setUniformValue("u_image", image);
    empty_->bind();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    empty_->release();
    restoreState();
}

void SceneRenderer::restoreState()
{
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}
