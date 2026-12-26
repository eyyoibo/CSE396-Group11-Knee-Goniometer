/**
 * @file scene_renderer.hpp
 * @brief Draws the posed character, its stool and the floor with OpenGL.
 *
 * Knows nothing about widgets. Every function needs the OpenGL context in which
 * initialize() was called to be current. The OpenGL state is left as QPainter
 * expects it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#pragma once

#include <QColor>
#include <QImage>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QSize>
#include <QString>
#include <memory>

#include "view3d/character_model.h"
#include "view3d/figure_rig.h"
#include "view3d/side_camera.h"

/** One picture. */
struct SceneView {
    const kg_rig_t *rig = nullptr;
    const kg_rig_pose_t *pose = nullptr;
    const kg_rig_pose_t *cameraPose = nullptr; ///< Pose with the camera's knee, or nullptr
    bool cameraLeg[2] = {false, false}; ///< The legs of it that are drawn
    kg_side_t nearSide = KG_RIGHT;
    double turn = 0.0; ///< 0 = from the side, 1 = from the front
    kg_side_camera_t camera{};
    double stool = 0.0; ///< 0 = no stool, 1 = completely there
};

class SceneRenderer : protected QOpenGLExtraFunctions
{
public:
    static const QColor kBackground;
    static const QColor kCameraColor;

    SceneRenderer() = default;
    SceneRenderer(const SceneRenderer &) = delete;
    SceneRenderer &operator=(const SceneRenderer &) = delete;

    /** Compiles the shaders and copies the model; an empty string on success. */
    QString initialize(const kg_character_model_t &model);

    /** Frees everything on the graphics card. */
    void release();

    bool ready() const { return ready_; }

    /** Draws into the framebuffer @p target of @p size pixels. */
    void draw(const SceneView &view, GLuint target, QSize size);

    /** Draws @p view over the picture in @p target, with the given opacity. */
    void drawOver(const SceneView &view, GLuint target, QSize size, float opacity);

    /**
     * Lays an image of the same size (Format_ARGB32_Premultiplied) over the picture. Labels
     * are painted by the processor: QPainter on an OpenGL widget stops for about 15 ms per
     * picture as soon as two widgets take turns.
     */
    void drawImage(const QImage &image, GLuint target);

    /** Frees the pictures that only drawOver() needs. */
    void releasePictures();

private:
    /**
     * Compiling takes about half a second, so widgets with shared OpenGL contexts
     * (Qt::AA_ShareOpenGLContexts) also share the programs.
     */
    struct Programs {
        QOpenGLShaderProgram shadow;
        QOpenGLShaderProgram body;
        QOpenGLShaderProgram ghost;
        QOpenGLShaderProgram wall;
        QOpenGLShaderProgram floor;
        QOpenGLShaderProgram picture;
    };
    struct Mesh {
        QOpenGLVertexArrayObject array;
        QOpenGLBuffer vertices{QOpenGLBuffer::VertexBuffer};
        QOpenGLBuffer indices{QOpenGLBuffer::IndexBuffer};
        int count = 0;
    };

    QString loadPrograms();
    QString build(QOpenGLShaderProgram &program, const QByteArray &vertex,
                  const QByteArray &fragment);
    void upload(Mesh &mesh, const kg_model_vertex_t *vertices, int vertexCount,
                const uint32_t *indices, int indexCount);
    void uploadStool();
    QString createShadowMap();
    void drawMesh(Mesh &mesh, int first, int count);
    void drawShadowMap(const SceneView &view);
    void setStudio(QOpenGLShaderProgram &program, const SceneView &view, QSize size);
    void drawFloor(const SceneView &view, QSize size);
    void drawBody(const SceneView &view, QSize size);
    void drawStool(const SceneView &view);
    void drawCameraLegs(const SceneView &view);
    void layOver(GLuint texture, GLuint target, QSize size, float opacity, bool image);
    void restoreState();

    bool ready_ = false;
    bool es_ = false;
    std::shared_ptr<Programs> programs_;
    std::unique_ptr<Mesh> body_;
    std::unique_ptr<Mesh> stool_;
    std::unique_ptr<QOpenGLVertexArrayObject> empty_;
    std::unique_ptr<QOpenGLFramebufferObject> smoothPicture_;
    std::unique_ptr<QOpenGLFramebufferObject> flatPicture_;
    GLuint imageTexture_ = 0;
    QSize imageSize_;
    GLuint shadowTexture_ = 0;
    GLuint shadowTarget_ = 0;
    int legFirst_[2] = {0, 0}; ///< Triangles of the shank and the foot in the index buffer
    int legCount_[2] = {0, 0};
    QVector4D materials_[KG_MODEL_MAX_MATERIALS];
    float shadowView_[16] = {};
    QVector3D key_;
    QVector3D fill_;
    QVector3D rim_;
};
